#pragma once

#include <cstdint>

namespace minilink {

// value 以上で最小の、alignment の倍数を返す。
// 前提：alignment は2のべき乗で、結果は64ビットに収まる。
std::uint64_t align_up(std::uint64_t value, std::uint64_t alignment);

}  // namespace minilink
