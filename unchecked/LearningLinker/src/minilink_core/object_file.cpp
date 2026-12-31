#include "minilink_core/object_file.h"

#include <algorithm>
#include <charconv>
#include <concepts>
#include <format>
#include <string_view>
#include <type_traits>
#include <utility>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"
#include "minilink_core/file_kind.h"

namespace minilink {
namespace {

// NULか、欄の終わりまでを文字列として読む。8文字ちょうどの名前には、終わりを示すNULがない。
// 複製はしない。結果は field と同じ場所を指す。
std::string_view read_fixed_string(std::span<const std::byte> field) {
    const std::string_view text = as_text(field);
    return text.substr(0, text.find('\0'));
}

// 通常の形式と /bigobj では、欄の幅と位置だけが違う。Record にその形を指定する。
template <typename Record>
Symbol read_symbol_fields(std::span<const std::byte> record) {
    using Number = decltype(Record::section_number);
    Symbol symbol;
    symbol.value = load_le<std::uint32_t>(record, offsetof(Record, value));
    const auto number =
        load_le<std::make_unsigned_t<Number>>(record, offsetof(Record, section_number));
    symbol.section_number = static_cast<Number>(number);
    if constexpr (sizeof(Number) == 2) {
        if (number <= coff::kMaxSectionNumber16) symbol.section_number = number;
    }
    symbol.type = load_le<std::uint16_t>(record, offsetof(Record, type));
    symbol.storage_class = load_le<std::uint8_t>(record, offsetof(Record, storage_class));
    return symbol;
}

// セクションヘッダーに書かれた、再配置の場所。
struct RelocationTable {
    std::uint32_t offset;
    std::uint16_t count;
    std::uint32_t section_address;
};

// 誤りの説明。関数を渡すと、誤りがあったときだけ呼んで文章を作る。
// 正しいファイルでは使わない文章を、シンボルの数だけ作ることを避ける。
class What {
public:
    What(const char* text) : text_(text) {}
    template <std::invocable F>
    What(const F& make)
        : make_(&make),
          call_([](const void* f) { return std::string((*static_cast<const F*>(f))()); }) {}

    std::string text() const { return call_ ? call_(make_) : text_; }

private:
    const char* text_ = "";
    const void* make_ = nullptr;
    std::string (*call_)(const void*) = nullptr;
};

class ObjectParser {
public:
    ObjectParser(ObjectFile& object, Diagnostics& diagnostics)
        : object_(object), reader_(object.bytes), diagnostics_(diagnostics) {}

    bool parse() {
        return check_kind() && parse_header() && parse_string_table() && parse_sections() &&
               parse_symbols() && parse_relocations();
    }

private:
    // 扱えない種類なら、理由と対処を報告する。
    bool check_kind() {
        switch (identify_file(object_.bytes)) {
            case FileKind::Object:
                return true;
            case FileKind::BigObject:
                object_.big = true;
                return true;
            case FileKind::LtcgObject:
                return unsupported(
                    "compiled with /GL and contains no machine code; recompile without /GL");
            case FileKind::ShortImport:
                return unsupported("a short import object; pass the import library instead");
            case FileKind::UnknownAnonymous:
                return unsupported("an anonymous object of an unknown kind");
            case FileKind::Archive:
                return unsupported("a library; libraries are not supported yet");
            case FileKind::Image:
                return unsupported("an executable image, not an object file");
            case FileKind::Resource:
                return unsupported("a compiled resource; convert it with cvtres first");
        }
        return false;
    }

    bool parse_header() { return object_.big ? parse_big_file_header() : parse_file_header(); }

    bool parse_big_file_header() {
        using Header = coff::BigFileHeader;
        const auto header = read(0, sizeof(Header), "file header");
        if (!header) return false;

        object_.machine = load_le<std::uint16_t>(*header, offsetof(coff::AnonymousHeader, machine));
        section_table_offset_ = sizeof(Header);
        section_count_ = load_le<std::uint32_t>(*header, offsetof(Header, number_of_sections));
        symbol_table_offset_ =
            load_le<std::uint32_t>(*header, offsetof(Header, pointer_to_symbol_table));
        symbol_count_ = load_le<std::uint32_t>(*header, offsetof(Header, number_of_symbols));
        symbol_size_ = sizeof(coff::BigSymbolRecord);
        return check_machine();
    }

    bool check_machine() {
        if (object_.machine == coff::kMachineAmd64 || object_.machine == coff::kMachineUnknown) {
            return true;
        }
        diagnostics_.error(
            DiagCode::UnsupportedMachine,
            std::format("{}: machine type 0x{:04X} is not supported (expected x64, 0x8664)",
                        object_.path, object_.machine));
        return false;
    }

    bool parse_file_header() {
        const auto header = read(0, sizeof(coff::FileHeader), "file header");
        if (!header) return false;

        object_.machine = load_le<std::uint16_t>(*header, offsetof(coff::FileHeader, machine));
        section_count_ =
            load_le<std::uint16_t>(*header, offsetof(coff::FileHeader, number_of_sections));
        section_table_offset_ =
            sizeof(coff::FileHeader) +
            load_le<std::uint16_t>(*header, offsetof(coff::FileHeader, size_of_optional_header));
        symbol_table_offset_ =
            load_le<std::uint32_t>(*header, offsetof(coff::FileHeader, pointer_to_symbol_table));
        symbol_count_ =
            load_le<std::uint32_t>(*header, offsetof(coff::FileHeader, number_of_symbols));
        return check_machine();
    }

    // シンボル表の範囲を確かめ、その直後にある文字列テーブルを取り出す。
    bool parse_string_table() {
        if (symbol_table_offset_ == 0) {  // シンボルも長い名前もない
            if (symbol_count_ == 0) return true;
            return malformed(std::format("{} symbols, but no symbol table", symbol_count_));
        }

        const std::uint64_t table_size = std::uint64_t{symbol_count_} * symbol_size_;
        const auto symbols = read(symbol_table_offset_, table_size, "symbol table");
        if (!symbols) return false;
        symbol_table_ = *symbols;

        const std::uint64_t offset = symbol_table_offset_ + table_size;
        const auto size_field = read(offset, sizeof(std::uint32_t), "string table size");
        if (!size_field) return false;
        const auto strings = read(offset, load_le<std::uint32_t>(*size_field, 0), "string table");
        if (!strings) return false;
        string_table_ = *strings;
        return true;
    }

    // offset は、先頭4バイトの大きさの欄も含めて数えた位置。
    std::optional<std::string_view> read_string(std::uint32_t offset, const What& what) {
        if (offset >= sizeof(std::uint32_t) && offset < string_table_.size()) {
            const std::string_view rest = as_text(string_table_.subspan(offset));
            if (const auto end = rest.find('\0'); end != rest.npos) return rest.substr(0, end);
        }
        malformed(std::format("{} has an invalid string table offset 0x{:X}", what.text(), offset));
        return std::nullopt;
    }

    bool parse_sections() {
        const auto table =
            read(section_table_offset_, std::uint64_t{section_count_} * sizeof(coff::SectionHeader),
                 "section table");
        if (!table) return false;

        bool ok = true;
        for (std::size_t i = 0; i < section_count_; ++i) {
            const auto header =
                table->subspan(i * sizeof(coff::SectionHeader), sizeof(coff::SectionHeader));
            ok = parse_section(header, i + 1) && ok;
        }
        return ok;
    }

    // "/77" のような名前は、文字列テーブルの位置を10進数で表す。
    std::optional<std::string_view> read_section_name(std::span<const std::byte> field,
                                                      std::size_t number) {
        const std::string_view name = read_fixed_string(field);
        if (!name.starts_with('/')) return name;

        std::uint32_t offset = 0;
        const char* const end = name.data() + name.size();
        const auto [last, error] = std::from_chars(name.data() + 1, end, offset);
        if (error != std::errc{} || last != end) {
            malformed(std::format("section #{} has an invalid name '{}'", number, name));
            return std::nullopt;
        }
        return read_string(offset, [&] { return std::format("section #{}", number); });
    }

    bool parse_section(std::span<const std::byte> header, std::size_t number) {
        auto u32 = [&](std::size_t offset) { return load_le<std::uint32_t>(header, offset); };

        const auto name =
            read_section_name(header.first(sizeof(coff::SectionHeader::name)), number);
        if (!name) return false;

        Section section;
        section.name = *name;
        section.size = u32(offsetof(coff::SectionHeader, size_of_raw_data));
        section.characteristics = u32(offsetof(coff::SectionHeader, characteristics));

        if (!(section.characteristics & coff::kSectionUninitializedData) && section.size != 0) {
            section.file_offset = u32(offsetof(coff::SectionHeader, pointer_to_raw_data));
            const auto data = read(section.file_offset, section.size, [&] {
                return std::format("section #{} ({})", number, section.name);
            });
            if (!data) return false;
            section.data = *data;
        }
        relocation_tables_.push_back(
            {.offset = u32(offsetof(coff::SectionHeader, pointer_to_relocations)),
             .count = load_le<std::uint16_t>(header,
                                             offsetof(coff::SectionHeader, number_of_relocations)),
             .section_address = u32(offsetof(coff::SectionHeader, virtual_address))});
        object_.sections.push_back(std::move(section));
        return true;
    }

    bool parse_symbols() {
        std::uint32_t index = 0;
        while (index < symbol_count_) {
            const auto record = symbol_table_.subspan(index * symbol_size_, symbol_size_);
            // 補助レコードの数は、どちらの形式でもレコードの最後の1バイトにある。
            const auto aux_count = std::to_integer<std::uint8_t>(record.back());
            if (aux_count > symbol_count_ - index - 1) {
                return malformed(
                    std::format("symbol #0x{:X} has too many auxiliary records", index));
            }
            const auto aux =
                symbol_table_.subspan((index + 1) * symbol_size_, aux_count * symbol_size_);
            if (!parse_symbol(record, aux, index)) return false;
            index += 1 + aux_count;
        }
        return check_weak_externals();
    }

    bool parse_symbol(std::span<const std::byte> record, std::span<const std::byte> aux,
                      std::uint32_t index) {
        Symbol symbol = object_.big ? read_symbol_fields<coff::BigSymbolRecord>(record)
                                    : read_symbol_fields<coff::SymbolRecord>(record);
        symbol.index = index;

        // 先頭4バイトが0なら、続く4バイトが文字列テーブルでの位置を表す。
        if (load_le<std::uint32_t>(record, 0) == 0) {
            const auto name = read_string(load_le<std::uint32_t>(record, 4),
                                          [&] { return std::format("symbol #0x{:X}", index); });
            if (!name) return false;
            symbol.name = *name;
        } else {
            symbol.name = read_fixed_string(record.first(sizeof(coff::SymbolRecord::name)));
        }

        if (symbol.section_number < coff::kSymbolDebug ||
            std::int64_t{symbol.section_number} > section_count_) {
            return malformed(std::format("symbol #0x{:X} ({}) refers to section {}", index,
                                         symbol.name, symbol.section_number));
        }
        if (!aux.empty()) parse_aux(symbol, aux);
        object_.symbols.push_back(std::move(symbol));
        return true;
    }

    // 補助レコードの形は、直前のシンボルの種類で決まる。使わない種類は読み飛ばす。
    void parse_aux(Symbol& symbol, std::span<const std::byte> aux) const {
        if (symbol.storage_class == coff::kClassFile) {
            symbol.aux = SourceFile{std::string(read_fixed_string(aux))};
        } else if (symbol.storage_class == coff::kClassWeakExternal) {
            symbol.aux = WeakExternal{
                load_le<std::uint32_t>(aux, offsetof(coff::AuxWeakExternal, tag_index)),
                load_le<std::uint32_t>(aux, offsetof(coff::AuxWeakExternal, characteristics))};
        } else if (symbol.storage_class == coff::kClassStatic && symbol.value == 0 &&
                   symbol.section_number > 0) {
            using Aux = coff::AuxSectionDefinition;
            std::uint32_t associated = load_le<std::uint16_t>(aux, offsetof(Aux, number));
            if (object_.big) {
                associated |= load_le<std::uint16_t>(aux, offsetof(Aux, number_high)) << 16;
            }
            symbol.aux = SectionDefinition{
                .length = load_le<std::uint32_t>(aux, offsetof(Aux, length)),
                .relocation_count =
                    load_le<std::uint16_t>(aux, offsetof(Aux, number_of_relocations)),
                .checksum = load_le<std::uint32_t>(aux, offsetof(Aux, checksum)),
                .associated_section = associated,
                .selection = load_le<std::uint8_t>(aux, offsetof(Aux, selection))};
        }
    }

    // 後ろのシンボルを指すこともあるので、すべて読んでから確かめる。
    bool check_weak_externals() {
        for (const Symbol& symbol : object_.symbols) {
            if (symbol.storage_class != coff::kClassWeakExternal) continue;
            const auto* weak = std::get_if<WeakExternal>(&symbol.aux);
            if (!weak || !object_.find_symbol(weak->target_index)) {
                return malformed(std::format("weak external #0x{:X} ({}) has no valid target",
                                             symbol.index, symbol.name));
            }
        }
        return true;
    }

    // 行き先のシンボルを確かめるので、シンボル表の後に読む。
    bool parse_relocations() {
        bool ok = true;
        for (std::size_t i = 0; i < object_.sections.size(); ++i) {
            auto what = [&] {
                return std::format("relocations of section #{} ({})", i + 1,
                                   object_.sections[i].name);
            };
            ok = parse_section_relocations(object_.sections[i], relocation_tables_[i], what) && ok;
        }
        return ok;
    }

    bool parse_section_relocations(Section& section, const RelocationTable& table,
                                   const What& what) {
        constexpr std::size_t kRecordSize = sizeof(coff::RelocationRecord);
        std::uint64_t count = table.count;
        std::uint64_t first = 0;
        if ((section.characteristics & coff::kSectionRelocOverflow) && count == 0xFFFF) {
            // 件数が16ビットに入らない。先頭のレコードが、自分も含めた実際の件数を持つ。
            const auto record = read(table.offset, kRecordSize, what);
            if (!record) return false;
            count =
                load_le<std::uint32_t>(*record, offsetof(coff::RelocationRecord, virtual_address));
            if (count == 0) return malformed(std::format("{} have an invalid count", what.text()));
            first = 1;
        }
        if (count == 0) return true;
        if (object_.machine == coff::kMachineUnknown) {
            // タイプの番号の意味は、機種によって違う。
            return malformed(std::format("{} need a machine type", what.text()));
        }

        const auto records = read(table.offset, count * kRecordSize, what);
        if (!records) return false;
        section.relocations.reserve(static_cast<std::size_t>(count - first));
        for (std::uint64_t i = first; i < count; ++i) {
            const auto record =
                records->subspan(static_cast<std::size_t>(i * kRecordSize), kRecordSize);
            if (!parse_relocation(section, record, table.section_address, what)) return false;
        }
        return true;
    }

    bool parse_relocation(Section& section, std::span<const std::byte> record,
                          std::uint32_t section_address, const What& what) {
        using Record = coff::RelocationRecord;
        const auto address = load_le<std::uint32_t>(record, offsetof(Record, virtual_address));
        Relocation relocation;
        relocation.offset = address - section_address;  // オブジェクトでは通常0を引く
        relocation.symbol_index =
            load_le<std::uint32_t>(record, offsetof(Record, symbol_table_index));
        relocation.type = load_le<std::uint16_t>(record, offsetof(Record, type));

        // 知らないタイプは、適用するときに誤りとする。ここでは幅を0とみなす。
        const RelocationInfo* info = find_relocation_info(relocation.type);
        const std::uint32_t width = info ? info->width : 0;
        if (address < section_address || relocation.offset > section.data.size() ||
            width > section.data.size() - relocation.offset) {
            return malformed(
                std::format("{}: address 0x{:X} is outside the section", what.text(), address));
        }
        if (relocation.type != coff::kRelAbsolute &&
            !object_.find_symbol(relocation.symbol_index)) {
            return malformed(std::format("{}: symbol #0x{:X} does not exist", what.text(),
                                         relocation.symbol_index));
        }
        section.relocations.push_back(relocation);
        return true;
    }

    bool unsupported(std::string_view reason) {
        diagnostics_.error(DiagCode::UnsupportedFileKind,
                           std::format("{}: this file is {}", object_.path, reason));
        return false;
    }

    // 形式の誤りを報告する。return文に書けるよう、常にfalseを返す。
    bool malformed(std::string_view message) {
        diagnostics_.error(DiagCode::MalformedObject, std::format("{}: {}", object_.path, message));
        return false;
    }

    // ファイルの一部を取り出す。範囲外なら、何を読もうとしたかを報告する。
    std::optional<std::span<const std::byte>> read(std::uint64_t offset, std::uint64_t size,
                                                   const What& what) {
        const auto bytes = reader_.slice(offset, size);
        if (bytes) return *bytes;
        diagnostics_.error(
            DiagCode::MalformedObject,
            std::format("{}: {} is outside the file (offset 0x{:X}, size 0x{:X}, file size 0x{:X})",
                        object_.path, what.text(), bytes.error().offset, bytes.error().size,
                        reader_.size()));
        return std::nullopt;
    }

    ObjectFile& object_;
    ByteReader reader_;
    Diagnostics& diagnostics_;
    std::uint64_t section_table_offset_ = 0;
    std::uint32_t section_count_ = 0;
    std::uint32_t symbol_table_offset_ = 0;
    std::uint32_t symbol_count_ = 0;
    std::size_t symbol_size_ = sizeof(coff::SymbolRecord);
    std::span<const std::byte> symbol_table_;
    std::span<const std::byte> string_table_;
    std::vector<RelocationTable> relocation_tables_;  // object_.sections と同じ順
};

}  // namespace

std::uint32_t Section::alignment() const {
    // 4ビットの値nが、2の(n-1)乗バイトを表す。0は指定なし、15は未定義。
    const std::uint32_t n = (characteristics & coff::kSectionAlignMask) >> 20;
    return n == 0 || n == 15 ? 0 : 1u << (n - 1);
}

bool Symbol::is_global() const {
    return storage_class == coff::kClassExternal || storage_class == coff::kClassWeakExternal;
}

bool Symbol::is_common() const {
    return storage_class == coff::kClassExternal && section_number == coff::kSymbolUndefined &&
           value != 0;
}

const Symbol* ObjectFile::find_symbol(std::uint32_t index) const {
    const auto it = std::ranges::lower_bound(symbols, index, {}, &Symbol::index);
    return it != symbols.end() && it->index == index ? &*it : nullptr;
}

std::optional<ObjectFile> parse_object(std::string path, FileData bytes, Diagnostics& diagnostics) {
    ObjectFile object;
    object.path = std::move(path);
    object.bytes = std::move(bytes);
    if (!ObjectParser(object, diagnostics).parse()) return std::nullopt;
    return object;
}

}  // namespace minilink
