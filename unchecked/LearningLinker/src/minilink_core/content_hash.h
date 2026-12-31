#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace minilink {

using Guid = std::array<std::byte, 16>;

// 内容から128ビットの値を計算する。同じ内容なら、いつも同じ値になる。
// 違うものを見分けるための値で、改ざんを防ぐ用途には使えない。
class ContentHash {
public:
    void add(std::span<const std::byte> bytes);
    Guid finish() const;

private:
    std::uint64_t a_ = 0xCBF29CE484222325;
    std::uint64_t b_ = 0x9E3779B97F4A7C15;
};

}  // namespace minilink
