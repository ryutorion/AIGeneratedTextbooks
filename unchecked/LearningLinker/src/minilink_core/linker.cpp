#include "minilink_core/linker.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "minilink_core/align.h"
#include "minilink_core/base_relocation.h"
#include "minilink_core/coff.h"
#include "minilink_core/comdat.h"
#include "minilink_core/common.h"
#include "minilink_core/debug_directory.h"
#include "minilink_core/entry_point.h"
#include "minilink_core/export.h"
#include "minilink_core/gc.h"
#include "minilink_core/icf.h"
#include "minilink_core/layout.h"
#include "minilink_core/linker_symbols.h"
#include "minilink_core/parallel.h"
#include "minilink_core/symbol_table.h"
#include "minilink_core/synthetic.h"
#include "minilink_core/text.h"
#include "minilink_core/tls.h"
#include "minilink_core/undefined.h"
#include "minilink_core/unwind.h"

namespace minilink {
namespace {

// 入力セクションの中身を、決められた位置に並べる。
ImageSection make_image_section(const OutputSection& output) {
    ImageSection result{.name = output.name,
                        .characteristics = output.characteristics,
                        .rva = output.rva,
                        .virtual_size = output.virtual_size};
    // コードのすき間は int 3 で埋める。誤って実行したら、そこで止まる。
    const std::byte padding{output.characteristics & coff::kSectionCode ? std::uint8_t{0xCC}
                                                                        : std::uint8_t{0}};
    for (const PlacedSection& input : output.inputs) {
        if (input.section->data.empty()) break;  // 初期値のない変数は後ろに集まっている
        result.data.resize(input.offset, padding);
        result.data.append_range(input.section->data);
    }
    return result;
}

// エントリーポイントのRVAを求める。定義があることは、確認済みとする。
std::optional<std::uint32_t> find_entry(const SymbolTable& symbols, const Layout& layout,
                                        const std::string& name, Diagnostics& diagnostics) {
    const Definition* definition = symbols.find(name);
    const Symbol& entry = *definition->symbol;
    if (entry.section_number > 0) {
        const std::size_t index = entry.section_number - 1;
        const Section& section = definition->object->sections[index];
        const Placement& placement = layout.placements[definition->object_index][index];
        if (placement.section_number != 0 && (section.characteristics & coff::kSectionExecute) &&
            entry.value < section.data.size()) {
            return placement.rva + entry.value;
        }
    }
    diagnostics.error(DiagCode::InvalidEntryPoint,
                      std::format("entry point '{}' is not in executable code", name));
    return std::nullopt;
}

// 定義の番地を求める。出力しないセクションにあるなら、値を返さない。
std::optional<RelocationTarget> find_target(const Definition& definition, const Layout& layout,
                                            std::uint64_t image_base) {
    const Symbol& symbol = *definition.symbol;
    if (symbol.section_number == kSymbolImage) return RelocationTarget{.rva = symbol.value};
    if (symbol.section_number < 0) {
        // 絶対シンボルは番地そのものを表すので、イメージベースを引いてRVAにそろえる。
        // 0より小さくなるときは、64ビットの2の補数で表す。
        return RelocationTarget{.rva = symbol.value - image_base, .absolute = true};
    }
    const Placement& placement =
        layout.placements[definition.object_index][symbol.section_number - 1];
    if (placement.section_number == 0) return std::nullopt;
    return RelocationTarget{.rva = std::uint64_t{placement.rva} + symbol.value,
                            .section_number = placement.section_number,
                            .offset_in_section = std::uint64_t{placement.offset} + symbol.value};
}

// 出力セクションのうち、inputs の部分に再配置を適用する。
// 番地そのものを書いた場所のRVAを、base_relocations に加える。
void relocate(ImageSection& image_section, const OutputSection& output,
              std::span<const PlacedSection> inputs, const ObjectList& objects,
              const DefinitionTable& definitions, const Layout& layout, std::uint64_t image_base,
              std::vector<std::uint32_t>& base_relocations, Diagnostics& diagnostics) {
    for (const PlacedSection& input : inputs) {
        const ObjectFile& object = *objects[input.object_index];
        if (input.section->relocations.empty()) continue;
        const auto data = std::span(image_section.data).subspan(input.offset, input.section->size);
        for (const Relocation& relocation : input.section->relocations) {
            if (relocation.type == coff::kRelAbsolute) continue;
            // 名前は、誤りを報告するときだけ探す。
            auto name = [&] { return object.find_symbol(relocation.symbol_index)->name; };
            auto where = [&] {
                return std::format("{}: relocation at {}+0x{:X}", object.path, input.section->name,
                                   relocation.offset);
            };
            const Definition& definition =
                definitions.at(input.object_index, relocation.symbol_index);
            if (!definition.symbol) {
                // 外部シンボルは確認済みなので、ここに来るのは、定義のない静的シンボルなど。
                diagnostics.error(DiagCode::UndefinedSymbol,
                                  std::format("{}: symbol '{}' is not defined", where(), name()));
                continue;
            }
            const auto target = find_target(definition, layout, image_base);
            if (!target) {
                diagnostics.error(
                    DiagCode::DiscardedSection,
                    std::format("{}: symbol '{}' is in a discarded section", where(), name()));
                continue;
            }
            const std::uint32_t rva = output.rva + input.offset;
            switch (apply_relocation(data, relocation, rva, *target, image_base)) {
                case RelocationResult::Applied:
                    if (relocation.type == coff::kRelAddr64 && !target->absolute) {
                        base_relocations.push_back(rva + relocation.offset);
                    }
                    break;
                case RelocationResult::OutOfReach:
                    diagnostics.error(
                        DiagCode::RelocationOutOfReach,
                        std::format("{}: symbol '{}' is out of reach", where(), name()));
                    break;
                case RelocationResult::Unsupported:
                    diagnostics.error(DiagCode::UnsupportedRelocation,
                                      std::format("{}: unsupported relocation type 0x{:X}", where(),
                                                  relocation.type));
                    break;
            }
        }
    }
}

// 1つの出力セクションを、入力セクションの組に分けて、並列に再配置する。
void relocate_in_parallel(ImageSection& image_section, const OutputSection& output,
                          const ObjectList& objects, const DefinitionTable& definitions,
                          const Layout& layout, std::uint64_t image_base, unsigned threads,
                          std::vector<std::uint32_t>& base_relocations, Diagnostics& diagnostics) {
    // 1つずつ配ると、仕事を配る手間のほうが大きくなる。
    constexpr std::size_t kBlockSize = 512;
    struct Result {
        std::vector<std::uint32_t> base_relocations;
        Diagnostics diagnostics;
    };
    const std::span all(output.inputs);
    std::vector<Result> results((all.size() + kBlockSize - 1) / kBlockSize);
    parallel_for(results.size(), threads, [&](std::size_t i) {
        const std::size_t first = i * kBlockSize;
        const auto inputs = all.subspan(first, std::min(kBlockSize, all.size() - first));
        relocate(image_section, output, inputs, objects, definitions, layout, image_base,
                 results[i].base_relocations, results[i].diagnostics);
    });
    // 終わった順ではなく、並んでいる順に集める。
    for (Result& result : results) {
        base_relocations.append_range(result.base_relocations);
        diagnostics.append(std::move(result.diagnostics));
    }
}

// 最後のセクションとして .reloc を加える。
void add_reloc_section(std::vector<std::uint32_t> base_relocations, Image& image,
                       Diagnostics& diagnostics) {
    std::vector<std::byte> data = make_base_relocations(std::move(base_relocations));
    if (data.empty()) return;
    const ImageSection& last = image.sections.back();
    const auto size = static_cast<std::uint32_t>(data.size());
    const auto rva =
        static_cast<std::uint32_t>(align_up(last.rva + last.virtual_size, kSectionAlignment));
    if (rva + data.size() > kMaxImageSize) {
        diagnostics.error(DiagCode::ImageTooLarge, "no room for .reloc within 2 GB");
        return;
    }
    image.sections.push_back({.name = ".reloc",
                              .characteristics = coff::kSectionInitializedData |
                                                 coff::kSectionDiscardable | coff::kSectionRead,
                              .rva = rva,
                              .virtual_size = size,
                              .data = std::move(data)});
    image.directories[pe::kDirectoryBaseRelocation] = {.rva = rva, .size = size};
}

// リソースの木は1つだけでなければならない。つなげても、2つ目は見つけてもらえない。
void check_resources(const ObjectList& objects, Diagnostics& diagnostics) {
    const std::string* first = nullptr;
    for (const auto& object : objects) {
        const bool has_tree = std::ranges::any_of(
            object->sections, [](const Section& s) { return s.live && s.name == ".rsrc$01"; });
        if (!has_tree) continue;
        if (first) {
            diagnostics.error(DiagCode::MultipleResources,
                              std::format("both {} and {} have resources; compile them together "
                                          "with one cvtres command",
                                          *first, object->path));
        } else {
            first = &object->path;
        }
    }
}

}  // namespace

std::optional<LinkResult> link_objects(Resolver& resolver, const Options& options,
                                       StageTimer& timer, Diagnostics& diagnostics) {
    timer.start("resolve symbols");
    const auto entry = choose_entry_point(options, resolver.symbols(), diagnostics);
    if (!entry) return std::nullopt;
    if (!entry->name.empty()) resolver.require(entry->name, "the entry point");
    resolver.load_members();
    if (const auto exports = resolver.exports(); !exports.empty()) {
        const std::string dll(file_name(options.output));
        resolver.add_object(make_export_table(dll, exports));
    }
    if (options.debug) resolver.add_object(make_debug_directory(options.pdb));
    const ObjectList& objects = resolver.objects();
    const SymbolTable& symbols = resolver.symbols();
    for (const auto& object : objects) drop_associated_sections(*object, diagnostics);
    if (auto commons = allocate_commons(symbols)) resolver.add_object(std::move(commons));
    report_undefined(objects, symbols, diagnostics);
    check_resources(objects, diagnostics);
    if (diagnostics.has_errors()) return std::nullopt;
    timer.start("bind references");
    const unsigned threads = choose_thread_count(options.threads);
    const DefinitionTable definitions(objects, symbols, threads);
    if (options.discard_unreferenced) {
        timer.start("discard (REF)");
        discard_unreferenced(objects, symbols, definitions, resolver.roots(), diagnostics);
    }
    std::vector<Fold> folds;
    if (options.fold_identical) {
        timer.start("fold (ICF)");
        folds = fold_identical_functions(objects, definitions, diagnostics);
    }

    timer.start("layout");
    std::optional<Layout> layout = make_layout(objects, diagnostics, resolver.layout_rules());
    if (!layout) return std::nullopt;
    apply_folds(folds, *layout);
    std::optional<std::uint32_t> entry_rva = 0;
    if (!entry->name.empty()) entry_rva = find_entry(symbols, *layout, entry->name, diagnostics);
    if (!entry_rva) return std::nullopt;

    const std::uint64_t default_base = options.dll ? kDefaultDllBase : kDefaultExeBase;
    Image image{.base = options.image_base.value_or(default_base),
                .dynamic_base = options.dynamic_base,
                .dll = options.dll,
                .subsystem = entry->subsystem,
                .entry_rva = *entry_rva};
    std::vector<std::uint32_t> base_relocations;
    image.directories[pe::kDirectoryExport] = find_range(*layout, ".edata");
    image.directories[pe::kDirectoryImport] = find_range(*layout, ".idata$2");
    image.directories[pe::kDirectoryResource] = find_range(*layout, ".rsrc");
    image.directories[pe::kDirectoryLoadConfig] = find_load_config(symbols, *layout);
    image.directories[pe::kDirectoryImportAddressTable] = find_range(*layout, ".idata$5");
    for (const OutputSection& output : layout->sections) {
        timer.start("copy sections");
        ImageSection& section = image.sections.emplace_back(make_image_section(output));
        timer.start("relocate");
        relocate_in_parallel(section, output, objects, definitions, *layout, image.base, threads,
                             base_relocations, diagnostics);
    }
    if (diagnostics.has_errors()) return std::nullopt;
    timer.start("finish tables");
    set_tls_directory(symbols, *layout, image);
    set_exception_directory(*layout, image, diagnostics);
    if (diagnostics.has_errors()) return std::nullopt;
    if (image.dynamic_base) add_reloc_section(std::move(base_relocations), image, diagnostics);
    if (diagnostics.has_errors()) return std::nullopt;
    set_debug_directory(symbols, *layout, image);  // ヘッダーの大きさが決まってから
    return LinkResult{std::move(image), std::move(*layout)};
}

}  // namespace minilink
