#include "minilink_core/pdb.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/codeview.h"
#include "minilink_core/coff.h"
#include "minilink_core/debug_info.h"
#include "minilink_core/pdb_format.h"
#include "minilink_core/pdb_hash.h"
#include "minilink_core/placed_symbols.h"

namespace minilink {
namespace {

using Bytes = std::vector<std::byte>;

void align4(Bytes& out) {
    while (out.size() % 4 != 0) out.push_back(std::byte{0});
}

std::uint32_t size32(const Bytes& bytes) {
    return static_cast<std::uint32_t>(bytes.size());
}

// 型の情報のストリーム。型は1つも入れない。
Bytes make_empty_types() {
    Bytes out;
    append(out, pdb::TypesHeader{.version = pdb::kTypesVersion,
                                 .header_size = sizeof(pdb::TypesHeader),
                                 .first_index = pdb::kFirstTypeIndex,
                                 .end_index = pdb::kFirstTypeIndex,
                                 .hash_stream = pdb::kNoStream,
                                 .hash_aux_stream = pdb::kNoStream,
                                 .hash_key_size = 4,
                                 .bucket_count = 0x3FFFF});
    return out;
}

// 名前で終わるレコードを、4の倍数の大きさにして加える。header は、名前の手前まで。
void append_record(Bytes& out, std::span<const std::byte> header, std::string_view name) {
    const std::size_t start = out.size();
    out.append_range(header);
    append_string(out, name);
    align4(out);
    store_le(std::span(out), start, static_cast<std::uint16_t>(out.size() - start - 2));
}

class PdbBuilder {
public:
    PdbBuilder(const Image& image, const Layout& layout, const ObjectList& objects,
               const SymbolTable& symbols, Diagnostics& diagnostics)
        : image_(image),
          layout_(layout),
          objects_(objects),
          symbols_(symbols),
          diagnostics_(diagnostics) {}

    Pdb build() {
        streams_.resize(5);
        streams_[pdb::kStreamTypes] = make_empty_types();
        streams_[pdb::kStreamIds] = make_empty_types();
        add_modules();
        const NamedStream names[] = {{"/names", add_stream(strings_.build())},
                                     {"/LinkInfo", add_stream({})}};
        Bytes info;
        append(info, pdb::InfoHeader{.version = pdb::kInfoVersion, .age = 1});
        info.append_range(make_named_stream_map(names));
        append(info, pdb::kFeatureVc140);
        streams_[pdb::kStreamInfo] = std::move(info);
        add_publics();
        add_globals();
        symbols_stream_ = add_stream(std::move(records_));
        streams_[pdb::kStreamDebugInfo] = make_debug_info();
        return Pdb{std::move(streams_)};
    }

private:
    std::uint16_t add_stream(Bytes data) {
        streams_.push_back(std::move(data));
        return static_cast<std::uint16_t>(streams_.size() - 1);
    }

    // オブジェクトごとに、関数と行番号のストリームを作る。
    void add_modules() {
        for (std::size_t i = 0; i < objects_.size(); ++i) {
            ModuleDebugInfo info = read_debug_info(*objects_[i], layout_.placements[i], strings_);
            if (info.malformed) {
                diagnostics_.warning(
                    DiagCode::MalformedDebugInfo,
                    std::format("{}: ignored invalid debug information", objects_[i]->path));
            }
            Bytes stream = info.symbols;
            stream.append_range(info.lines);
            append(stream, std::uint32_t{0});  // ほかのストリームを指す表の大きさ
            module_streams_.push_back(add_stream(std::move(stream)));
            modules_.push_back(std::move(info));
        }
    }

    // 関数の名前から、モジュールの中のレコードを探すための表。
    void add_globals() {
        std::vector<SymbolName> names;
        for (std::size_t i = 0; i < modules_.size(); ++i) {
            for (const DebugFunction& function : modules_[i].functions) {
                names.push_back({function.name, size32(records_)});
                const pdb::ProcRef header{
                    .kind = function.is_global ? cv::kProcRef : cv::kLocalProcRef,
                    .symbol_offset = function.offset,
                    .module_number = static_cast<std::uint16_t>(i + 1)};
                append_record(records_,
                              std::as_bytes(std::span(&header, 1)).first(pdb::kProcRefSize),
                              function.name);
            }
        }
        globals_stream_ = add_stream(make_symbol_hash(names));
    }

    // 外部シンボルの名前と場所。
    void add_publics() {
        std::vector<SymbolName> names;
        struct Address {
            std::uint16_t section;
            std::uint32_t offset;
            std::uint32_t record;
        };
        std::vector<Address> addresses;
        for (const PlacedSymbol& s : collect_symbols(layout_, objects_, symbols_)) {
            if (!s.symbol->is_global()) continue;
            const std::uint32_t record = size32(records_);
            names.push_back({s.symbol->name, record});
            addresses.push_back({s.section_number, s.offset, record});

            const pdb::PublicSymbol header{.kind = pdb::kSymbolPublic,
                                           .flags = s.is_function() ? pdb::kPublicFunction : 0,
                                           .offset = s.offset,
                                           .section = s.section_number};
            append_record(records_,
                          std::as_bytes(std::span(&header, 1)).first(pdb::kPublicSymbolSize),
                          s.symbol->name);
        }
        const Bytes hash = make_symbol_hash(names);
        std::ranges::sort(addresses, {}, [](const Address& a) {
            return std::tuple(a.section, a.offset, a.record);
        });

        Bytes publics;
        append(publics, pdb::PublicsHeader{
                            .hash_size = size32(hash),
                            .address_map_size = static_cast<std::uint32_t>(addresses.size() * 4)});
        publics.append_range(hash);
        for (const Address& a : addresses) append(publics, a.record);

        publics_stream_ = add_stream(std::move(publics));
    }

    Bytes make_debug_info() {
        const std::vector<pdb::Contribution> contributions = make_contributions();
        const Bytes modules = make_modules(contributions);
        Bytes contribution_bytes;
        append(contribution_bytes, pdb::kContributionsVersion);
        contribution_bytes.append_range(std::as_bytes(std::span(contributions)));
        const Bytes section_map = make_section_map();
        const Bytes files = make_files();
        const Bytes edit_names = DebugStrings().build();

        // 追加のストリームの番号。6番目が、EXEのセクションヘッダーの写し。
        std::uint16_t extra[11];
        std::ranges::fill(extra, pdb::kNoStream);
        extra[5] = add_stream(make_section_headers(image_));

        Bytes out;
        append(out, pdb::DebugInfoHeader{.signature = -1,
                                         .version = pdb::kDebugInfoVersion,
                                         .age = 1,
                                         .globals_stream = globals_stream_,
                                         .build_number = 0x8000 | (14 << 8),
                                         .publics_stream = publics_stream_,
                                         .symbols_stream = symbols_stream_,
                                         .modules_size = size32(modules),
                                         .contributions_size = size32(contribution_bytes),
                                         .section_map_size = size32(section_map),
                                         .files_size = size32(files),
                                         .streams_size = sizeof(extra),
                                         .edit_names_size = size32(edit_names),
                                         .machine = coff::kMachineAmd64});
        out.append_range(modules);
        out.append_range(contribution_bytes);
        out.append_range(section_map);
        out.append_range(files);
        out.append_range(edit_names);
        out.append_range(std::as_bytes(std::span(extra)));
        return out;
    }

    // 番地の順に並ぶ。
    std::vector<pdb::Contribution> make_contributions() const {
        std::vector<pdb::Contribution> result;
        for (std::size_t i = 0; i < layout_.sections.size(); ++i) {
            for (const PlacedSection& input : layout_.sections[i].inputs) {
                if (input.section->size == 0) continue;
                result.push_back({.section = static_cast<std::uint16_t>(i + 1),
                                  .offset = input.offset,
                                  .size = input.section->size,
                                  .characteristics = input.section->characteristics,
                                  .module_index = static_cast<std::uint16_t>(input.object_index)});
            }
        }
        return result;
    }

    // 1つのオブジェクトが、1つのモジュールになる。
    Bytes make_modules(std::span<const pdb::Contribution> contributions) const {
        std::vector<const pdb::Contribution*> first(objects_.size());
        for (const pdb::Contribution& c : contributions) {
            if (!first[c.module_index]) first[c.module_index] = &c;
        }
        Bytes out;
        for (std::size_t i = 0; i < objects_.size(); ++i) {
            append(out, pdb::ModuleHeader{
                            .first = first[i] ? *first[i]
                                              : pdb::Contribution{.section = 0xFFFF,
                                                                  .size = 0xFFFFFFFF,
                                                                  .module_index = 0xFFFF},
                            .stream = module_streams_[i],
                            .symbols_size = size32(modules_[i].symbols),
                            .lines_size = size32(modules_[i].lines),
                            .file_count = static_cast<std::uint16_t>(modules_[i].files.size())});
            append_string(out, objects_[i]->path);
            append_string(out, objects_[i]->path);
            align4(out);
        }
        return out;
    }

    // セクションの大きさと保護属性。最後に、絶対番地を表す1項目を加える。
    Bytes make_section_map() const {
        const auto count = static_cast<std::uint16_t>(image_.sections.size() + 1);
        Bytes out;
        append(out, count);
        append(out, count);
        for (std::uint16_t i = 1; i <= count; ++i) {
            pdb::SectionMapEntry entry{
                .frame = i, .section_name = 0xFFFF, .class_name = 0xFFFF, .length = 0xFFFFFFFF};
            if (i == count) {
                entry.flags = 0x208;  // 32ビットの、絶対番地
            } else {
                const ImageSection& section = image_.sections[i - 1u];
                entry.flags = 0x108;  // 32ビットの、セクションの番号
                if (section.characteristics & coff::kSectionRead) entry.flags |= 1;
                if (section.characteristics & coff::kSectionWrite) entry.flags |= 2;
                if (section.characteristics & coff::kSectionExecute) entry.flags |= 4;
                entry.length = section.virtual_size;
            }
            append(out, entry);
        }
        return out;
    }

    // モジュールごとの、ソースファイルの一覧。
    Bytes make_files() const {
        DebugStrings names;
        Bytes counts;
        Bytes name_offsets;
        Bytes out;
        append(out, static_cast<std::uint16_t>(objects_.size()));
        append(out, std::uint16_t{0});  // 合計の数。16ビットに入らないので、使われていない
        for (std::size_t i = 0; i < modules_.size(); ++i) {
            append(out, static_cast<std::uint16_t>(i));
            append(counts, static_cast<std::uint16_t>(modules_[i].files.size()));
            for (const std::string& file : modules_[i].files) append(name_offsets, names.add(file));
        }
        out.append_range(counts);
        out.append_range(name_offsets);
        out.append_range(names.data());
        align4(out);
        return out;
    }

    const Image& image_;
    const Layout& layout_;
    const ObjectList& objects_;
    const SymbolTable& symbols_;
    Diagnostics& diagnostics_;
    std::vector<Bytes> streams_;
    DebugStrings strings_;
    std::vector<ModuleDebugInfo> modules_;
    std::vector<std::uint16_t> module_streams_;
    Bytes records_;  // 公開シンボルと、関数への参照
    std::uint16_t symbols_stream_ = 0;
    std::uint16_t publics_stream_ = 0;
    std::uint16_t globals_stream_ = 0;
};

}  // namespace

void Pdb::set_guid(const Guid& guid) {
    std::ranges::copy(guid, streams[pdb::kStreamInfo].begin() + offsetof(pdb::InfoHeader, guid));
}

Pdb make_pdb(const Image& image, const Layout& layout, const ObjectList& objects,
             const SymbolTable& symbols, Diagnostics& diagnostics) {
    return PdbBuilder(image, layout, objects, symbols, diagnostics).build();
}

}  // namespace minilink
