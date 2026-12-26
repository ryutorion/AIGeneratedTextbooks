#pragma once

#include "gmem/Assert.h"

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>

namespace gmem {

// アライメントを指定しないときの既定値。malloc や operator new と同じ 16 バイト。
inline constexpr std::size_t kDefaultAlignment = __STDCPP_DEFAULT_NEW_ALIGNMENT__;

// キャッシュラインの大きさ（x64 では 64 バイト）
inline constexpr std::size_t kCacheLineSize = std::hardware_destructive_interference_size;

//------------------------------------------------------------------------------
// 整数のアライメント
//------------------------------------------------------------------------------

// value が 2 のべき乗（1, 2, 4, 8, ...）なら true。0 は 2 のべき乗ではない。
[[nodiscard]] constexpr bool IsPowerOfTwo(std::size_t value) noexcept
{
    return std::has_single_bit(value);
}

// 整数版をテンプレートにしているのは、後で定義するポインタ版との曖昧さを避けるため。
// 引数が std::size_t だと、AlignUp(0, 16) の 0 がヌルポインタにも変換できてしまい、
// どちらを呼ぶか決められなくなる。テンプレートなら整数がそのまま T に一致する。

// value を alignment の倍数に切り上げる。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr T AlignUp(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    const auto mask = static_cast<T>(alignment - 1);
    return static_cast<T>((value + mask) & ~mask);
}

// value を alignment の倍数に切り下げる。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr T AlignDown(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    return static_cast<T>(value & ~static_cast<T>(alignment - 1));
}

// value が alignment の倍数なら true。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr bool IsAligned(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    return (value & static_cast<T>(alignment - 1)) == 0;
}

//------------------------------------------------------------------------------
// ポインタのアライメント
//
// アドレスの計算は整数（std::uintptr_t）で行うが、新しいポインタは元のポインタに
// バイト数を足して作る。整数からポインタに戻す（reinterpret_cast）よりも、
// コンパイラや解析ツールにとって「どのメモリを指すポインタか」が明確になる。
//------------------------------------------------------------------------------

[[nodiscard]] inline std::uintptr_t ToAddress(const void* ptr) noexcept
{
    return reinterpret_cast<std::uintptr_t>(ptr);
}

// ptr を alignment に合わせるために必要なバイト数（0 以上 alignment 未満）
[[nodiscard]] inline std::size_t AlignmentPadding(const void* ptr, std::size_t alignment) noexcept
{
    const std::uintptr_t address = ToAddress(ptr);
    return AlignUp(address, alignment) - address;
}

[[nodiscard]] inline bool IsAligned(const void* ptr, std::size_t alignment) noexcept
{
    return IsAligned(ToAddress(ptr), alignment);
}

[[nodiscard]] inline std::byte* AlignUp(std::byte* ptr, std::size_t alignment) noexcept
{
    return ptr + AlignmentPadding(ptr, alignment);
}

[[nodiscard]] inline void* AlignUp(void* ptr, std::size_t alignment) noexcept
{
    return AlignUp(static_cast<std::byte*>(ptr), alignment);
}

//------------------------------------------------------------------------------
// ポインタ演算
//------------------------------------------------------------------------------

// ptr から bytes バイト進めたポインタ
[[nodiscard]] inline std::byte* PtrAdd(void* ptr, std::size_t bytes) noexcept
{
    return static_cast<std::byte*>(ptr) + bytes;
}

[[nodiscard]] inline const std::byte* PtrAdd(const void* ptr, std::size_t bytes) noexcept
{
    return static_cast<const std::byte*>(ptr) + bytes;
}

// last - first のバイト数
[[nodiscard]] inline std::ptrdiff_t PtrDiff(const void* last, const void* first) noexcept
{
    return static_cast<const std::byte*>(last) - static_cast<const std::byte*>(first);
}

// ptr が [begin, begin + size) の範囲にあれば true
[[nodiscard]] inline bool IsInRange(const void* ptr, const void* begin, std::size_t size) noexcept
{
    const std::uintptr_t address = ToAddress(ptr);
    const std::uintptr_t first = ToAddress(begin);
    return address >= first && address - first < size;
}

} // namespace gmem
