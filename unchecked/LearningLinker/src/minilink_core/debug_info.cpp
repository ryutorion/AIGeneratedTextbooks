#include "minilink_core/debug_info.h"

#include <algorithm>
#include <cstring>
#include <span>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/codeview.h"
#include "minilink_core/coff.h"
#include "minilink_core/pdb_hash.h"

namespace minilink {
namespace {

using Bytes = std::vector<std::byte>;

std::size_t align4(std::size_t size) {
    return (size + 3) / 4 * 4;
}

// offset から始まる、NULで終わる文字列。範囲外なら空を返す。
std::string_view text_at(std::span<const std::byte> data, std::size_t offset) {
    if (offset >= data.size()) return {};
    const std::string_view rest = as_text(data.subspan(offset));
    return rest.substr(0, rest.find('\0'));
}

bool opens_scope(std::uint16_t kind) {
    constexpr std::uint16_t kKinds[] = {
        cv::kThunk,       cv::kBlock,        cv::kWith,       cv::kLocalProc,   cv::kGlobalProc,
        cv::kLocalProcId, cv::kGlobalProcId, cv::kInlineSite, cv::kInlineSite2, cv::kSeparatedCode};
    return std::ranges::find(kKinds, kind) != std::end(kKinds);
}

class ModuleReader {
public:
    ModuleReader(const ObjectFile& object, const std::vector<Placement>& placements,
                 DebugStrings& strings)
        : object_(object), placements_(placements), strings_(strings) {}

    ModuleDebugInfo read() {
        append(info_.symbols, cv::kSignature);
        for (const Section& section : object_.sections) {
            if (section.name != ".debug$S" || !section.live) continue;
            const Bytes data = relocate(section);
            if (!read_section(data)) info_.malformed = true;
        }
        if (!add_files()) {
            // ファイル名が分からない行番号は、使えない。
            info_.malformed = true;
            info_.lines.clear();
            info_.files.clear();
        }
        return std::move(info_);
    }

private:
    // 関数の番地を書き込む。出力にない関数は、セクションの番号が0のまま残る。
    Bytes relocate(const Section& section) const {
        Bytes data(section.data.begin(), section.data.end());
        for (const Relocation& r : section.relocations) {
            const Symbol* symbol = object_.find_symbol(r.symbol_index);
            if (!symbol || symbol->section_number <= 0) continue;
            if (r.type != coff::kRelSection && r.type != coff::kRelSecRel) continue;
            // 名前で定義を探すと、ほかのオブジェクトの同じ関数が見つかることがある。
            // ここで知りたいのは、このオブジェクトの関数が使われたかどうか。
            const Placement& placement = placements_[symbol->section_number - 1u];
            if (placement.section_number == 0) continue;
            const RelocationTarget target{
                .rva = placement.rva + symbol->value,
                .section_number = placement.section_number,
                .offset_in_section = std::uint64_t{placement.offset} + symbol->value};
            apply_relocation(data, r, 0, target, 0);
        }
        return data;
    }

    bool read_section(std::span<const std::byte> data) {
        if (data.size() < 4 || load_le<std::uint32_t>(data, 0) != cv::kSignature) return false;
        const ByteReader reader(data);
        for (std::size_t offset = 4; offset < data.size();) {
            const auto header = reader.slice(offset, sizeof(cv::SubsectionHeader));
            if (!header) return false;
            const auto kind = load_le<std::uint32_t>(*header, 0);
            const auto size = load_le<std::uint32_t>(*header, 4);
            const auto body = reader.slice(offset + header->size(), size);
            if (!body) return false;
            if (kind == cv::kSymbols && !read_symbols(*body)) return false;
            if (kind == cv::kLines && !read_lines(*body)) return false;
            // この2つは、1つのオブジェクトに1つずつある。
            if (kind == cv::kStrings) object_strings_.assign_range(*body);
            if (kind == cv::kFiles) files_.assign_range(*body);
            offset = align4(offset + header->size() + size);
        }
        return true;
    }

    bool read_symbols(std::span<const std::byte> data) {
        const ByteReader reader(data);
        std::size_t depth = 0;     // 関数やブロックの入れ子の深さ
        std::size_t function = 0;  // 今の関数のレコードの位置。0なら、残さない
        for (std::size_t offset = 0; offset < data.size();) {
            const auto header = reader.slice(offset, sizeof(cv::RecordHeader));
            if (!header) return false;
            const std::size_t size = std::size_t{load_le<std::uint16_t>(*header, 0)} + 2;
            const auto kind = load_le<std::uint16_t>(*header, 2);
            const auto record = reader.slice(offset, size);
            if (!record || size < sizeof(cv::RecordHeader)) return false;
            offset += size;

            if (opens_scope(kind)) {
                if (depth++ == 0) function = add_function(*record, kind);
            } else if (kind == cv::kEnd || kind == cv::kProcIdEnd || kind == cv::kInlineSiteEnd) {
                if (depth == 0) return false;
                if (--depth != 0 || function == 0) continue;
                store_le(std::span(info_.symbols), function + cv::kProcEnd,
                         static_cast<std::uint32_t>(info_.symbols.size()));
                append(info_.symbols, cv::RecordHeader{.size = 2, .kind = cv::kEnd});
                function = 0;
            } else if (kind == cv::kObjectName || kind == cv::kCompile3) {
                add_record(*record);
            }
        }
        return depth == 0;
    }

    // レコードの大きさを4の倍数にして加える。加えた位置を返す。
    std::size_t add_record(std::span<const std::byte> record) {
        const std::size_t position = info_.symbols.size();
        info_.symbols.append_range(record);
        info_.symbols.resize(align4(info_.symbols.size()));
        store_le(std::span(info_.symbols), position,
                 static_cast<std::uint16_t>(info_.symbols.size() - position - 2));
        return position;
    }

    // 残さない関数なら0を返す。
    std::size_t add_function(std::span<const std::byte> record, std::uint16_t kind) {
        const bool is_global = kind == cv::kGlobalProc || kind == cv::kGlobalProcId;
        const bool is_local = kind == cv::kLocalProc || kind == cv::kLocalProcId;
        if (!is_global && !is_local) return 0;
        if (record.size() <= cv::kProcName) return 0;
        if (load_le<std::uint16_t>(record, cv::kProcSection) == 0) return 0;

        const std::size_t position = add_record(record);
        const std::span out = std::span(info_.symbols).subspan(position);
        store_le(out, 2, is_global ? cv::kGlobalProc : cv::kLocalProc);
        store_le(out, cv::kProcParent, 0u);
        store_le(out, cv::kProcNext, 0u);
        store_le(out, cv::kProcType, 0u);  // 型は入れないので、「型なし」にする
        info_.functions.push_back({.name = std::string(text_at(record, cv::kProcName)),
                                   .offset = static_cast<std::uint32_t>(position),
                                   .is_global = is_global});
        return position;
    }

    bool read_lines(std::span<const std::byte> data) {
        if (data.size() < sizeof(cv::LinesHeader)) return false;
        if (load_le<std::uint16_t>(data, offsetof(cv::LinesHeader, section)) == 0) return true;
        add_lines_part(cv::kLines, data);
        return true;
    }

    void add_lines_part(std::uint32_t kind, std::span<const std::byte> data) {
        append(info_.lines,
               cv::SubsectionHeader{.kind = kind,
                                    .size = static_cast<std::uint32_t>(align4(data.size()))});
        info_.lines.append_range(data);
        info_.lines.resize(align4(info_.lines.size()));
    }

    // ファイル名の位置を、PDB全体の文字列表の位置に書き換える。
    // 行番号の表は、このファイル表の中の位置でファイルを指すので、並びと大きさは変えない。
    bool add_files() {
        if (info_.lines.empty()) return true;
        if (files_.empty()) return false;
        for (std::size_t offset = 0; offset < files_.size();) {
            if (files_.size() - offset < cv::kFileHeaderSize) return false;
            const std::string_view name =
                text_at(object_strings_, load_le<std::uint32_t>(files_, offset));
            if (name.empty()) return false;
            store_le(std::span(files_), offset, strings_.add(name));
            info_.files.emplace_back(name);
            const auto checksum_size = std::to_integer<std::size_t>(files_[offset + 4]);
            offset = align4(offset + cv::kFileHeaderSize + checksum_size);
        }
        add_lines_part(cv::kFiles, files_);
        return true;
    }

    const ObjectFile& object_;
    const std::vector<Placement>& placements_;
    DebugStrings& strings_;
    ModuleDebugInfo info_;
    Bytes object_strings_;
    Bytes files_;
};

}  // namespace

std::uint32_t DebugStrings::add(std::string_view text) {
    const auto [it, inserted] =
        offsets_.try_emplace(std::string(text), static_cast<std::uint32_t>(data_.size()));
    if (inserted) append_string(data_, text);
    return it->second;
}

Bytes DebugStrings::build() const {
    // 文字列から位置を探すための表。0は「なし」なので、空の文字列は入れない。
    const auto capacity = static_cast<std::uint32_t>(offsets_.size() * 2);
    std::vector<std::uint32_t> slots(capacity);
    for (std::size_t offset = 1; offset < data_.size();) {
        const std::string_view text = text_at(data_, offset);
        std::uint32_t i = hash_pdb_string(text) % capacity;
        while (slots[i] != 0) i = (i + 1) % capacity;
        slots[i] = static_cast<std::uint32_t>(offset);
        offset += text.size() + 1;
    }

    Bytes out;
    append(out, std::uint32_t{0xEFFEEFFE});
    append(out, std::uint32_t{1});  // ハッシュの計算方法
    append(out, static_cast<std::uint32_t>(data_.size()));
    out.append_range(data_);
    append(out, capacity);
    out.append_range(std::as_bytes(std::span(slots)));
    append(out, static_cast<std::uint32_t>(offsets_.size() - 1));
    return out;
}

ModuleDebugInfo read_debug_info(const ObjectFile& object, const std::vector<Placement>& placements,
                                DebugStrings& strings) {
    return ModuleReader(object, placements, strings).read();
}

}  // namespace minilink
