#include "minilink_core/align.h"

namespace minilink {

std::uint64_t align_up(std::uint64_t value, std::uint64_t /*alignment*/) {
    return value;  // まだ何もしない
}

}  // namespace minilink
