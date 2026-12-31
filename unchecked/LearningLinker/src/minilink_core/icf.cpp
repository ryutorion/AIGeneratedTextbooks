#include "minilink_core/icf.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>

#include "minilink_core/coff.h"
#include "minilink_core/comdat.h"

namespace minilink {
namespace {

// 比べる対象になるセクション。関数と、その道連れ（.pdata と .xdata）。
struct Node {
    std::size_t object_index = 0;
    std::size_t section_index = 0;
    bool is_function = false;
    std::string_view name;               // 代表シンボル。診断に使う
    std::vector<std::size_t> followers;  // 道連れの、nodes_ での番号
    std::size_t color = 0;               // 同じ値なら、今のところ区別できない
};

class Folder {
public:
    Folder(const ObjectList& objects, const DefinitionTable& definitions)
        : objects_(objects), definitions_(definitions) {
        for (std::size_t i = 0; i < objects.size(); ++i) add_nodes(i);
    }

    std::vector<Fold> run(Diagnostics& diagnostics) {
        std::size_t count = paint_by_contents();
        // 参照先の色も含めて塗り直す。色の数が増えなくなったら、もう分かれない。
        for (std::size_t previous = 0; previous != count;) {
            previous = count;
            count = paint_by_references();
        }

        std::vector<Fold> folds;
        std::map<std::size_t, const Node*> kept;  // 色ごとに、最初に見つけた関数
        for (const Node& node : nodes_) {
            if (!node.is_function) continue;
            const auto [it, added] = kept.try_emplace(node.color, &node);
            if (added) continue;
            const Node& into = *it->second;
            section(node).live = false;
            for (const std::size_t follower : node.followers)
                section(nodes_[follower]).live = false;
            folds.push_back(
                {node.object_index, node.section_index, into.object_index, into.section_index});
            diagnostics.verbose([&] {
                return std::format("folded {}\n    into {}", diagnostics.display_name(node.name),
                                   diagnostics.display_name(into.name));
            });
        }
        return folds;
    }

private:
    void add_nodes(std::size_t object_index) {
        ObjectFile& object = *objects_[object_index];
        node_of_.emplace_back(object.sections.size(), kNone);
        const std::vector<Comdat> comdats = find_comdats(object);
        for (const Comdat& comdat : comdats) {
            const Section& s = object.sections[comdat.section_index];
            const bool is_function = (s.characteristics & coff::kSectionExecute) != 0;
            const bool is_follower =
                comdat.selection == coff::kSelectAssociative && !s.name.starts_with(".debug$");
            if (!s.live || (!is_function && !is_follower)) continue;
            node_of_.back()[comdat.section_index] = nodes_.size();
            nodes_.push_back({.object_index = object_index,
                              .section_index = comdat.section_index,
                              .is_function = is_function && !is_follower,
                              .name = comdat.leader ? comdat.leader->name : s.name});
        }
        for (const Comdat& comdat : comdats) {
            const std::size_t follower = node_of_.back()[comdat.section_index];
            if (follower == kNone || comdat.selection != coff::kSelectAssociative) continue;
            const std::size_t parent = node_of_.back()[comdat.associated_section - 1];
            if (parent != kNone) nodes_[parent].followers.push_back(follower);
        }
    }

    Section& section(const Node& node) const {
        return objects_[node.object_index]->sections[node.section_index];
    }

    // 最初の色：属性、中身、再配置の位置と種類で決める。参照先は見ない。
    std::size_t paint_by_contents() {
        using Places = std::vector<std::pair<std::uint32_t, std::uint16_t>>;
        std::map<std::tuple<std::uint32_t, std::uint32_t, std::string_view, Places>, std::size_t>
            colors;
        for (Node& node : nodes_) {
            const Section& s = section(node);
            Places places;
            for (const Relocation& r : s.relocations) places.emplace_back(r.offset, r.type);
            const std::string_view data(reinterpret_cast<const char*>(s.data.data()),
                                        s.data.size());
            node.color = colors
                             .try_emplace({s.characteristics, s.size, data, std::move(places)},
                                          colors.size())
                             .first->second;
        }
        return colors.size();
    }

    // 今の色と、参照先と道連れの色の並びから、新しい色を決める。
    std::size_t paint_by_references() {
        std::vector<std::size_t> same_color(nodes_.size());  // 色ごとの、セクションの数
        for (const Node& node : nodes_) ++same_color[node.color];

        std::size_t count = 0;
        std::map<std::vector<std::uint64_t>, std::size_t> colors;
        std::vector<std::size_t> next;
        for (const Node& node : nodes_) {
            if (same_color[node.color] == 1) {  // もう分かれないので、比べる必要がない
                next.push_back(count++);
                continue;
            }
            std::vector<std::uint64_t> key = {node.color};
            for (const std::size_t follower : node.followers) {
                key.push_back(nodes_[follower].color);
            }
            for (const Relocation& r : section(node).relocations) append_target(node, r, key);
            const auto [it, added] = colors.try_emplace(std::move(key), count);
            if (added) ++count;
            next.push_back(it->second);
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i) nodes_[i].color = next[i];
        return count;
    }

    void append_target(const Node& node, const Relocation& relocation,
                       std::vector<std::uint64_t>& key) const {
        const Definition& definition = definitions_.at(node.object_index, relocation.symbol_index);
        const std::int32_t number = definition.symbol ? definition.symbol->section_number : 0;
        const std::uint64_t value = definition.symbol ? definition.symbol->value : 0;
        if (number > 0) {
            const std::size_t target = node_of_[definition.object_index][number - 1];
            if (target != kNone) {
                key.insert(key.end(), {0, nodes_[target].color, value});
                return;
            }
        }
        // 比べる対象ではないものは、まったく同じ場所のときだけ等しい。
        key.insert(key.end(),
                   {1, definition.object_index, static_cast<std::uint32_t>(number), value});
    }

    static constexpr std::size_t kNone = SIZE_MAX;

    const ObjectList& objects_;
    const DefinitionTable& definitions_;
    std::vector<Node> nodes_;
    std::vector<std::vector<std::size_t>> node_of_;  // [オブジェクト][セクション] の番号
};

}  // namespace

std::vector<Fold> fold_identical_functions(const ObjectList& objects,
                                           const DefinitionTable& definitions,
                                           Diagnostics& diagnostics) {
    return Folder(objects, definitions).run(diagnostics);
}

void apply_folds(const std::vector<Fold>& folds, Layout& layout) {
    for (const Fold& fold : folds) {
        layout.placements[fold.object_index][fold.section_index] =
            layout.placements[fold.into_object][fold.into_section];
    }
}

}  // namespace minilink
