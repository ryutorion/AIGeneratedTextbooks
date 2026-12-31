#include "minilink_core/comdat.h"

#include <algorithm>
#include <format>
#include <variant>

#include "minilink_core/coff.h"

namespace minilink {
namespace {

bool same_contents(const Section& a, const Section& b) {
    return a.size == b.size && std::ranges::equal(a.data, b.data) &&
           a.relocations.size() == b.relocations.size();
}

}  // namespace

std::vector<Comdat> find_comdats(const ObjectFile& object) {
    std::vector<Comdat> comdats;
    // 添字はセクション番号-1、値は comdats での位置+1。0はCOMDATではないか、決定済み。
    std::vector<std::size_t> waiting(object.sections.size());

    for (const Symbol& symbol : object.symbols) {
        if (symbol.section_number <= 0) continue;
        const std::size_t index = symbol.section_number - 1;
        const auto* definition = std::get_if<SectionDefinition>(&symbol.aux);
        if (definition && definition->selection != 0 &&
            (object.sections[index].characteristics & coff::kSectionComdat)) {
            comdats.push_back({.section_index = index,
                               .selection = definition->selection,
                               .associated_section = definition->associated_section});
            waiting[index] = comdats.size();
        } else if (waiting[index] != 0) {
            // セクションを表すシンボルの、次に現れるシンボルが代表になる。
            comdats[waiting[index] - 1].leader = &symbol;
            waiting[index] = 0;
        }
    }
    return comdats;
}

void ComdatSelector::add_object(ObjectFile& object, Diagnostics& diagnostics) {
    for (const Comdat& comdat : find_comdats(object)) {
        if (comdat.selection == coff::kSelectAssociative) continue;  // 相手が決まってから決める
        if (!comdat.leader || comdat.leader->storage_class != coff::kClassExternal) continue;

        const Chosen next{&object, comdat.section_index, comdat.selection};
        const auto [it, added] = chosen_.try_emplace(comdat.leader->name, next);
        if (!added) select(it->second, next, comdat.leader->name, diagnostics);
    }
}

void ComdatSelector::select(Chosen& current, const Chosen& next, std::string_view name,
                            Diagnostics& diagnostics) {
    auto conflict = [&](std::string_view reason) {
        diagnostics.error(
            DiagCode::ComdatMismatch,
            std::format("{} of symbol {}\n    in {}\n    and in {}", reason,
                        diagnostics.display_name(name), current.object->path, next.object->path));
        next.section().live = false;
    };

    std::uint8_t selection = current.selection;
    if (selection != next.selection) {
        // ANY と LARGEST の組み合わせは、LARGEST とみなす。
        const auto [low, high] = std::minmax(selection, next.selection);
        if (low != coff::kSelectAny || high != coff::kSelectLargest) {
            return conflict("conflicting COMDAT selections");
        }
        selection = current.selection = coff::kSelectLargest;
    }

    switch (selection) {
        case coff::kSelectNoDuplicates:
            return;  // どちらも残し、シンボル表で重複として報告する
        case coff::kSelectSameSize:
            if (current.section().size != next.section().size) return conflict("different sizes");
            break;
        case coff::kSelectExactMatch:
            if (!same_contents(current.section(), next.section())) {
                return conflict("different contents");
            }
            break;
        case coff::kSelectLargest:
            if (next.section().size > current.section().size) {
                current.section().live = false;
                current = next;
                return;
            }
            break;
        default:
            break;  // ANY：先に見つけたものを使う
    }
    next.section().live = false;
}

void drop_associated_sections(ObjectFile& object, Diagnostics& diagnostics) {
    // 添字はセクション番号。値は従う相手の番号で、0なら独立している。
    std::vector<std::uint32_t> parent(object.sections.size() + 1);
    for (const Comdat& comdat : find_comdats(object)) {
        if (comdat.selection != coff::kSelectAssociative) continue;
        const std::uint32_t target = comdat.associated_section;
        if (target == 0 || target > object.sections.size()) {
            diagnostics.error(DiagCode::MalformedObject,
                              std::format("{}: section #{} is associated with section {}",
                                          object.path, comdat.section_index + 1, target));
            continue;
        }
        parent[comdat.section_index + 1] = target;
    }

    for (std::size_t number = 1; number < parent.size(); ++number) {
        // 相手の相手…とたどる。セクションの数より多く進んだら、輪になっている。
        std::size_t root = number;
        std::size_t steps = 0;
        while (parent[root] != 0 && steps <= parent.size()) {
            root = parent[root];
            ++steps;
        }
        if (parent[root] != 0) {
            diagnostics.error(
                DiagCode::MalformedObject,
                std::format("{}: section #{} has a circular association", object.path, number));
        } else if (!object.sections[root - 1].live) {
            object.sections[number - 1].live = false;
        }
    }
}

}  // namespace minilink
