#pragma once

#include "Image.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// 画像の中の位置。左上が(0, 0)、右下が(1, 1)。
using Uv = std::array<float, 2>;
using UvTriangle = std::array<Uv, 3>;

// 小さな三角形の状態。値は、D3D12_RAYTRACING_OPACITY_MICROMAP_STATEと同じ。
enum class MicroState : std::uint8_t
{
    Transparent,        // すべて透明。レイは通り抜ける
    Opaque,             // すべて不透明。レイは必ず当たる
    UnknownTransparent, // 両方が混ざっていて、中央は透明
    UnknownOpaque,      // 両方が混ざっていて、中央は不透明
};

// 三角形1つ分の、不透明度の地図。
struct OpacityMap
{
    std::vector<std::byte> bits;         // 1つの状態に2ビット。下のビットから詰める
    std::array<std::uint32_t, 4> counts{}; // MicroStateごとの数
};

// 三角形をlevel回、4つずつに分け、GPUが決めた順番で渡す。
void Subdivide(const UvTriangle& triangle, std::uint32_t level, const std::function<void(const UvTriangle&)>& visit);

// 画像の不透明度が半分以上の所を、不透明とみなす。迷う所は、必ずUnknownにする。
MicroState Classify(const Image& image, const UvTriangle& triangle);
OpacityMap BakeOpacity(const Image& image, const UvTriangle& triangle, std::uint32_t level);
