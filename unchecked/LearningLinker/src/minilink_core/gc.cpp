#include "minilink_core/gc.h"

#include <cstddef>
#include <format>
#include <vector>

#include "minilink_core/coff.h"
#include "minilink_core/comdat.h"

namespace minilink {
namespace {

struct SectionId {
    std::size_t object_index;
    std::size_t section_index;
};

bool can_discard(const Section& section) {
    return (section.characteristics & coff::kSectionComdat) != 0;
}

bool is_debug(const Section& section) {
    return section.name.starts_with(".debug$");
}

class Marker {
public:
    Marker(const ObjectList& objects, const DefinitionTable& definitions)
        : objects_(objects), definitions_(definitions) {
        for (const auto& object : objects) {
            reached_.emplace_back(object->sections.size());
            followers_.emplace_back(object->sections.size());
            for (const Comdat& comdat : find_comdats(*object)) {
                if (comdat.selection != coff::kSelectAssociative) continue;
                followers_.back()[comdat.associated_section - 1].push_back(comdat.section_index);
            }
        }
    }

    void mark(std::size_t object_index, std::size_t section_index) {
        if (!objects_[object_index]->sections[section_index].live) return;
        if (reached_[object_index][section_index]) return;
        reached_[object_index][section_index] = true;
        waiting_.push_back({object_index, section_index});
    }

    void mark(const Definition& definition) {
        if (definition.symbol && definition.symbol->section_number > 0) {
            mark(definition.object_index, definition.symbol->section_number - 1);
        }
    }

    // 印を付けたセクションから参照されるものに、印を付けていく。
    void run() {
        while (!waiting_.empty()) {
            const SectionId id = waiting_.back();
            waiting_.pop_back();
            const ObjectFile& object = *objects_[id.object_index];
            for (const std::size_t follower : followers_[id.object_index][id.section_index]) {
                mark(id.object_index, follower);
            }
            const Section& section = object.sections[id.section_index];
            if (is_debug(section)) continue;  // デバッグ情報のために残すことはしない
            for (const Relocation& relocation : section.relocations) {
                mark(definitions_.at(id.object_index, relocation.symbol_index));
            }
        }
    }

    bool reached(std::size_t object_index, std::size_t section_index) const {
        return reached_[object_index][section_index];
    }

private:
    const ObjectList& objects_;
    const DefinitionTable& definitions_;
    std::vector<std::vector<bool>> reached_;
    // followers_[オブジェクト][セクション] は、道連れになるセクション（第16章）
    std::vector<std::vector<std::vector<std::size_t>>> followers_;
    std::vector<SectionId> waiting_;
};

}  // namespace

void discard_unreferenced(const ObjectList& objects, const SymbolTable& symbols,
                          const DefinitionTable& definitions, std::span<const std::string> roots,
                          Diagnostics& diagnostics) {
    Marker marker(objects, definitions);
    for (std::size_t i = 0; i < objects.size(); ++i) {
        for (std::size_t j = 0; j < objects[i]->sections.size(); ++j) {
            if (!can_discard(objects[i]->sections[j])) marker.mark(i, j);
        }
    }
    for (const std::string& name : roots) {
        if (const Definition* definition = symbols.find(name)) marker.mark(*definition);
    }
    marker.run();

    for (std::size_t i = 0; i < objects.size(); ++i) {
        ObjectFile& object = *objects[i];
        for (const Comdat& comdat : find_comdats(object)) {
            if (!comdat.leader || !object.sections[comdat.section_index].live ||
                marker.reached(i, comdat.section_index)) {
                continue;
            }
            diagnostics.verbose([&] {
                return std::format("discarded {} from {}",
                                   diagnostics.display_name(comdat.leader->name), object.path);
            });
        }
        for (std::size_t j = 0; j < object.sections.size(); ++j) {
            if (!marker.reached(i, j)) object.sections[j].live = false;
        }
    }
}

}  // namespace minilink
