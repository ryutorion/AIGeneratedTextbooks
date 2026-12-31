#include "minilink_core/map_file.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "minilink_core/coff.h"
#include "minilink_core/placed_symbols.h"

namespace minilink {
namespace {

// ".idata$5$0001$i" のように長く分かれた名前は、2つ目の $ より前でまとめる。
std::string_view group_name(std::string_view name) {
    const std::size_t first = name.find('$');
    return name.substr(0, name.find('$', first == std::string_view::npos ? first : first + 1));
}

const char* class_name(std::uint32_t characteristics) {
    if (characteristics & coff::kSectionCode) return "CODE";
    return characteristics & coff::kSectionInitializedData ? "DATA" : "BSS";
}

void append_groups(std::string& out, const Layout& layout) {
    out += " Start         Length     Name                   Class\n";
    for (std::size_t i = 0; i < layout.sections.size(); ++i) {
        const auto& inputs = layout.sections[i].inputs;
        for (auto it = inputs.begin(); it != inputs.end();) {
            const std::string_view name = group_name(it->section->name);
            const auto end = std::find_if(it, inputs.end(), [&](const PlacedSection& input) {
                return group_name(input.section->name) != name;
            });
            const PlacedSection& last = *std::prev(end);
            std::format_to(std::back_inserter(out), " {:04x}:{:08x} {:08x}H {:<22} {}\n", i + 1,
                           it->offset, last.offset + last.section->size - it->offset, name,
                           class_name(it->section->characteristics));
            it = end;
        }
    }
}

void append_objects(std::string& out, const Layout& layout, const ObjectList& objects) {
    std::vector<std::uint64_t> sizes(objects.size());
    for (const OutputSection& output : layout.sections) {
        for (const PlacedSection& input : output.inputs) {
            sizes[input.object_index] += input.section->size;
        }
    }
    std::vector<std::pair<std::uint64_t, std::string_view>> list;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        if (sizes[i] != 0) list.emplace_back(sizes[i], objects[i]->path);
    }
    std::ranges::stable_sort(list, std::greater{},
                             &std::pair<std::uint64_t, std::string_view>::first);
    out += "\n Size       Object\n";
    for (const auto& [size, path] : list) {
        std::format_to(std::back_inserter(out), " {:08x}H {}\n", size, path);
    }
}

// 外部シンボルか、静的な関数のどちらかだけを書く。
void append_symbols(std::string& out, std::span<const PlacedSymbol> all, bool is_public,
                    const ObjectList& objects, std::uint64_t base) {
    for (const PlacedSymbol& s : all) {
        if (s.symbol->is_global() != is_public) continue;
        std::format_to(std::back_inserter(out), " {:04x}:{:08x}       {:<26} {:016x} {}\n",
                       s.section_number, s.offset, s.symbol->name, base + s.rva,
                       objects[s.object_index]->path);
    }
}

}  // namespace

std::string make_map(const std::string& name, const Image& image, const Layout& layout,
                     const ObjectList& objects, const SymbolTable& symbols) {
    std::vector<PlacedSymbol> all = collect_symbols(layout, objects, symbols);
    std::ranges::sort(all, {}, [&](const PlacedSymbol& s) {
        return std::tuple(s.rva, s.symbol->name, std::string_view(objects[s.object_index]->path));
    });

    std::string out =
        std::format(" {}\n\n Preferred load address is {:016x}\n\n", name, image.base);
    append_groups(out, layout);
    append_objects(out, layout, objects);
    out += "\n  Address         Publics by Value              Rva+Base         Object\n\n";
    append_symbols(out, all, true, objects, image.base);
    std::format_to(std::back_inserter(out),
                   "\n entry point at        {:016x}\n\n Static symbols\n\n",
                   image.entry_rva == 0 ? 0 : image.base + image.entry_rva);
    append_symbols(out, all, false, objects, image.base);
    return out;
}

}  // namespace minilink
