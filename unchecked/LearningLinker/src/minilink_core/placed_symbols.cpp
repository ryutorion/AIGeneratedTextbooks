#include "minilink_core/placed_symbols.h"

namespace minilink {

bool PlacedSymbol::is_function() const {
    constexpr std::uint16_t kFunctionType = 0x20;
    return symbol->type == kFunctionType;
}

std::vector<PlacedSymbol> collect_symbols(const Layout& layout, const ObjectList& objects,
                                          const SymbolTable& symbols) {
    std::vector<PlacedSymbol> result;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        for (const Symbol& symbol : objects[i]->symbols) {
            if (symbol.section_number <= 0) continue;
            const Placement& placement = layout.placements[i][symbol.section_number - 1];
            if (placement.section_number == 0) continue;
            const PlacedSymbol placed{.symbol = &symbol,
                                      .object_index = i,
                                      .rva = placement.rva + symbol.value,
                                      .section_number = placement.section_number,
                                      .offset = placement.offset + symbol.value};
            if (symbol.is_global()) {
                if (resolve(i, *objects[i], symbol, symbols).symbol != &symbol) continue;
            } else if (!placed.is_function()) {
                continue;
            }
            result.push_back(placed);
        }
    }
    return result;
}

}  // namespace minilink
