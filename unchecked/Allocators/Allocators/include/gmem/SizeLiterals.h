#pragma once

#include <cstddef>

// メモリの大きさを読みやすく書くためのリテラル。
//   using namespace gmem::literals;
//   constexpr std::size_t kLevelBudget = 512_MiB;

namespace gmem::literals {

[[nodiscard]] consteval std::size_t operator""_KiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024;
}

[[nodiscard]] consteval std::size_t operator""_MiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024 * 1024;
}

[[nodiscard]] consteval std::size_t operator""_GiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024 * 1024 * 1024;
}

} // namespace gmem::literals
