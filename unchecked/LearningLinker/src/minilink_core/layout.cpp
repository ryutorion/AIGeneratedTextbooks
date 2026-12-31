#include "minilink_core/layout.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "minilink_core/align.h"
#include "minilink_core/coff.h"
#include "minilink_core/image.h"

namespace minilink {
namespace {

constexpr std::size_t kMaxSections = 96;  // Windowsのローダーの上限

constexpr std::uint32_t kAccessMask =
    coff::kSectionExecute | coff::kSectionRead | coff::kSectionWrite;
constexpr std::uint32_t kContentMask =
    coff::kSectionCode | coff::kSectionInitializedData | coff::kSectionUninitializedData;

// リンカーが保護機能の表を作るための材料。minilinkは表を作らないので、出力しない。
bool is_guard_input(std::string_view name) {
    constexpr std::string_view kNames[] = {".gfids", ".giats", ".gljmp", ".gehcont"};
    return std::ranges::contains(kNames, name.substr(0, name.find('$')));
}

// 実行時に必要なセクションだけを出力する。
bool is_needed(const Section& section) {
    if (!section.live) return false;
    if (section.characteristics & (coff::kSectionInfo | coff::kSectionRemove)) return false;
    if (section.name.starts_with(".debug$") || is_guard_input(section.name)) return false;
    return section.size != 0;
}

// 名前と保護属性が同じ出力セクションを探す。なければ作る。
OutputSection& find_or_add(std::vector<OutputSection>& sections, std::string_view name,
                           std::uint32_t access) {
    const auto it = std::ranges::find_if(sections, [&](const OutputSection& s) {
        return s.name == name && (s.characteristics & kAccessMask) == access;
    });
    if (it != sections.end()) return *it;
    return sections.emplace_back(
        OutputSection{.name = std::string(name), .characteristics = access});
}

bool has_contents(const PlacedSection& input) {
    return !input.section->data.empty();
}

}  // namespace

pe::DataDirectory find_range(const Layout& layout, std::string_view prefix) {
    for (const OutputSection& output : layout.sections) {
        // 名前順に並んでいるので、同じ prefix のものは続いている。
        const auto matches = [&](const PlacedSection& input) {
            return input.section->name.starts_with(prefix);
        };
        const auto first = std::ranges::find_if(output.inputs, matches);
        if (first == output.inputs.end()) continue;
        const auto last = std::find_if_not(first, output.inputs.end(), matches);
        const PlacedSection& back = *std::prev(last);
        return {.rva = output.rva + first->offset,
                .size = back.offset + back.section->size - first->offset};
    }
    return {};
}

std::string_view LayoutRules::output_name(std::string_view input_name) const {
    // ".text$mn" の "$" より前が名前になる。
    std::string_view name = input_name.substr(0, input_name.find('$'));
    // ".a=.b" と ".b=.c" があれば、".a" は ".c" になる。
    for (std::size_t step = 0; step <= merges_.size(); ++step) {
        const auto it = merges_.find(name);
        if (it == merges_.end()) return name;
        name = it->second;
    }
    return {};
}

std::uint32_t LayoutRules::access(std::string_view output_name,
                                  std::uint32_t default_access) const {
    const auto it = access_.find(output_name);
    return it != access_.end() ? it->second : default_access;
}

std::optional<Layout> make_layout(const ObjectList& objects, Diagnostics& diagnostics,
                                  const LayoutRules& rules) {
    // 出力しないセクションの section_number は、0のまま残る。
    Layout layout;
    for (const auto& object : objects) {
        layout.placements.emplace_back(object->sections.size());
    }

    // 1. 入力セクションを、見つけた順にまとめる。
    for (std::size_t i = 0; i < objects.size(); ++i) {
        for (std::size_t j = 0; j < objects[i]->sections.size(); ++j) {
            const Section& input = objects[i]->sections[j];
            if (!is_needed(input)) continue;
            const std::string_view name = rules.output_name(input.name);
            if (name.empty()) {
                diagnostics.error(
                    DiagCode::CircularMerge,
                    std::format("circular /MERGE options for section '{}'", input.name));
                return std::nullopt;
            }
            const std::uint32_t access = rules.access(name, input.characteristics & kAccessMask);
            if ((access & coff::kSectionWrite) && (access & coff::kSectionExecute)) {
                diagnostics.error(DiagCode::WritableCode,
                                  std::format("{}: section '{}' is both writable and executable",
                                              objects[i]->path, input.name));
                return std::nullopt;
            }
            OutputSection& output = find_or_add(layout.sections, name, access);
            output.characteristics |= input.characteristics & kContentMask;
            output.inputs.push_back({.section = &input, .object_index = i, .section_index = j});
        }
    }
    if (layout.sections.size() >= kMaxSections) {
        diagnostics.error(DiagCode::TooManySections,
                          std::format("the output would have {} sections; Windows allows {}",
                                      layout.sections.size() + 1, kMaxSections));
        return std::nullopt;
    }

    // 名前順に並べる。".CRT$XCA" と ".CRT$XCZ" の間に、".CRT$XCU" が入る。
    // 名前が同じものは、見つけた順を保つ。初期値のないものは、ファイルに書かずに済むように、
    // 名前によらず後ろに集める。
    for (OutputSection& output : layout.sections) {
        std::ranges::stable_sort(output.inputs, {}, [](const PlacedSection& input) {
            return std::pair(!has_contents(input), std::string_view(input.section->name));
        });
        if (has_contents(output.inputs.front())) {
            output.characteristics &= ~coff::kSectionUninitializedData;
        }
    }

    // 2. 前から順に番地を割り当てる。計算は64ビットで行い、上限を超えたら止める。
    // 後で .reloc を加えられるように、ヘッダーに1つ分の余裕を持たせる。
    std::uint64_t rva = first_section_rva(layout.sections.size() + 1);
    std::uint16_t number = 0;
    for (OutputSection& output : layout.sections) {
        output.rva = static_cast<std::uint32_t>(rva);
        ++number;
        for (PlacedSection& input : output.inputs) {
            const std::uint32_t alignment = input.section->alignment();
            rva = align_up(rva, alignment == 0 ? 16 : alignment);
            input.offset = static_cast<std::uint32_t>(rva - output.rva);
            layout.placements[input.object_index][input.section_index] = {
                .rva = static_cast<std::uint32_t>(rva),
                .offset = input.offset,
                .section_number = number};
            rva += input.section->size;
            if (rva > kMaxImageSize) {
                diagnostics.error(
                    DiagCode::ImageTooLarge,
                    std::format("the output is larger than 2 GB (in section '{}')", output.name));
                return std::nullopt;
            }
        }
        output.virtual_size = static_cast<std::uint32_t>(rva - output.rva);
        rva = align_up(rva, kSectionAlignment);
    }

    return layout;
}

}  // namespace minilink
