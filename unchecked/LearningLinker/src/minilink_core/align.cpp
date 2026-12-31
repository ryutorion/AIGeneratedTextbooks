#include "minilink_core/align.h"

#include <bit>
#include <cassert>

namespace minilink {

std::uint64_t align_up(std::uint64_t value, std::uint64_t alignment) {
    assert(std::has_single_bit(alignment));
    const std::uint64_t mask = alignment - 1;
    return (value + mask) & ~mask;
}

}  // namespace minilink
