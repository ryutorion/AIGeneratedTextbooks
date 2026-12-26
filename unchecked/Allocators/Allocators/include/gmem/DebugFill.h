#pragma once

#include "gmem/Config.h"

#include <cstddef>
#include <cstring>

namespace gmem {

// 確保した直後のメモリを埋める値。初期化を忘れた変数を見つけやすくする
inline constexpr std::byte kAllocatedFill{0xCD};

// 解放したメモリを埋める値。解放済みのメモリを使い続けるバグを見つけやすくする
inline constexpr std::byte kFreedFill{0xDD};

// GMEM_ENABLE_DEBUG_FILL が有効なときだけ、[ptr, ptr + size) を value で埋める。
// 無効なときは何もしない（呼び出しごと最適化で消える）。
inline void DebugFill([[maybe_unused]] void* ptr, [[maybe_unused]] std::size_t size,
                      [[maybe_unused]] std::byte value) noexcept
{
#if GMEM_ENABLE_DEBUG_FILL
    std::memset(ptr, static_cast<int>(value), size);
#endif
}

} // namespace gmem
