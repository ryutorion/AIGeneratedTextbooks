#include "minilink_core/common.h"

#include <algorithm>
#include <bit>
#include <cstdint>

#include "minilink_core/coff.h"
#include "minilink_core/synthetic.h"

namespace minilink {

std::unique_ptr<ObjectFile> allocate_commons(const SymbolTable& symbols) {
    constexpr std::uint32_t kBss =
        coff::kSectionUninitializedData | coff::kSectionRead | coff::kSectionWrite;
    constexpr std::uint32_t kMaxAlignment = 32;

    const auto commons = symbols.commons();
    if (commons.empty()) return nullptr;
    SyntheticObject object("<common>");
    for (const Symbol* symbol : commons) {
        // 必要なアラインメントは書かれていないので、大きさから決める。
        const std::uint32_t size = symbol->value;
        const std::uint32_t alignment = size >= kMaxAlignment ? kMaxAlignment : std::bit_ceil(size);
        const int section =
            object.add_uninitialized_section(".bss", kBss | alignment_flag(alignment), size);
        object.add_symbol(std::string(symbol->name), section, 0);
    }
    return object.finish();
}

}  // namespace minilink
