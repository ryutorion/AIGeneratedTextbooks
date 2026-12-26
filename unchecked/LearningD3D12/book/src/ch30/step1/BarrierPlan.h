#pragma once

#include "Barrier.h"

#include <cstdint>
#include <span>
#include <vector>

// パスが宣言した使い方から、必要なバリアを決める。GPUには触らないので、単体テストで確かめられる。

// pass番目のパスが、texture番目のテクスチャを、useの使い方をする。
struct TextureAccess
{
    std::uint32_t pass = 0;
    std::uint32_t texture = 0;
    ResourceUse use{};
};

// passのすぐ前に置くバリア。passがパスの数と等しければ、最後のパスの後に置く。
struct PlannedBarrier
{
    std::uint32_t pass = 0;
    std::uint32_t texture = 0;
    ResourceUse before{};
    ResourceUse after{};
};

// 書き込みを含む使い方か。
bool IsWrite(const ResourceUse& use);

// accessesは、パスの順に並べる。outsideは、テクスチャごとの、フレームの始まりと終わりでの使い方。
// 1つのパスが同じテクスチャを2回宣言したら、例外を投げる。
std::vector<PlannedBarrier> PlanBarriers(std::span<const ResourceUse> outside, std::span<const TextureAccess> accesses,
                                         std::uint32_t passCount);
