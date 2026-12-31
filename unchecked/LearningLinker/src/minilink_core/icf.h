#pragma once

#include <cstddef>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// 「このセクションの代わりに、あのセクションを使う」という記録。
struct Fold {
    std::size_t object_index = 0;
    std::size_t section_index = 0;
    std::size_t into_object = 0;
    std::size_t into_section = 0;
};

// 中身も参照先も同じCOMDATの関数を見つけ、1つを残して、ほかの live を false にする。
std::vector<Fold> fold_identical_functions(const ObjectList& objects,
                                           const DefinitionTable& definitions,
                                           Diagnostics& diagnostics);

// まとめた関数への参照が、残した関数へ向くようにする。
void apply_folds(const std::vector<Fold>& folds, Layout& layout);

}  // namespace minilink
