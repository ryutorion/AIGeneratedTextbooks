#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// 出力に入ったシンボルと、その場所。
struct PlacedSymbol {
    const Symbol* symbol = nullptr;
    std::size_t object_index = 0;
    std::uint32_t rva = 0;
    std::uint16_t section_number = 0;  // 出力セクションの番号。1から始まる
    std::uint32_t offset = 0;          // 出力セクションの先頭からの距離

    bool is_function() const;
};

// 外部シンボルと静的な関数を集める。捨てたものや、選ばれなかった定義は含めない。
// オブジェクトの順、その中ではシンボル表の順に並ぶ。
std::vector<PlacedSymbol> collect_symbols(const Layout& layout, const ObjectList& objects,
                                          const SymbolTable& symbols);

}  // namespace minilink
