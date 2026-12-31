#include "minilink_core/content_hash.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace minilink {
namespace {

// 1つの値を混ぜる。掛け算は上の桁へ、右シフトは下の桁へ、違いを広げる。
std::uint64_t mix(std::uint64_t hash, std::uint64_t value, std::uint64_t factor) {
    hash = (hash ^ value) * factor;
    return hash ^ (hash >> 32);
}

}  // namespace

void ContentHash::add(std::span<const std::byte> bytes) {
    // 長さも混ぜる。「ab」「c」と「a」「bc」を区別するため。
    std::uint64_t value = bytes.size();
    for (std::size_t i = 0;; i += sizeof(value)) {
        a_ = mix(a_, value, 0x100000001B3);
        b_ = mix(b_, std::rotl(value, 32), 0xFF51AFD7ED558CCD);
        if (i >= bytes.size()) return;
        value = 0;
        std::memcpy(&value, bytes.data() + i, std::min(sizeof(value), bytes.size() - i));
    }
}

Guid ContentHash::finish() const {
    return std::bit_cast<Guid>(
        std::array{mix(a_, b_, 0xFF51AFD7ED558CCD), mix(b_, a_, 0xC4CEB9FE1A85EC53)});
}

}  // namespace minilink
