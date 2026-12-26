#include "BarrierPlan.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <tuple>

bool IsWrite(const ResourceUse& use)
{
    constexpr D3D12_BARRIER_ACCESS writes =
        D3D12_BARRIER_ACCESS_RENDER_TARGET | D3D12_BARRIER_ACCESS_UNORDERED_ACCESS |
        D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE | D3D12_BARRIER_ACCESS_COPY_DEST;
    return (use.access & writes) != 0;
}

namespace
{
// 読むだけで、並べ方も同じなら、間にバリアは要らない。
bool CanShare(const ResourceUse& a, const ResourceUse& b)
{
    return !IsWrite(a) && !IsWrite(b) && a.layout == b.layout;
}
} // namespace

std::vector<bool> FindNeededPasses(const std::vector<bool>& keep, std::span<const TextureAccess> accesses,
                                   std::uint32_t passCount)
{
    std::vector<bool> neededTextures = keep;
    std::vector<bool> neededPasses(passCount, false);

    // 後ろのパスからさかのぼる。必要なテクスチャに書くパスは必要で、そのパスが読むテクスチャも必要になる。
    for (std::uint32_t pass = passCount; pass-- > 0;)
    {
        const auto own = std::ranges::equal_range(accesses, pass, {}, &TextureAccess::pass);
        neededPasses[pass] =
            own.empty() || std::ranges::any_of(own, [&](const TextureAccess& access)
                                               { return IsWrite(access.use) && neededTextures[access.texture]; });
        if (neededPasses[pass])
        {
            for (const TextureAccess& access : own)
            {
                neededTextures[access.texture] = true;
            }
        }
    }
    return neededPasses;
}

std::vector<PlannedBarrier> PlanBarriers(std::span<const ResourceUse> outside, std::span<const TextureAccess> accesses,
                                         std::uint32_t passCount)
{
    std::vector<PlannedBarrier> barriers;
    std::vector<TextureAccess> uses;
    for (std::uint32_t texture = 0; texture < outside.size(); ++texture)
    {
        uses.clear();
        std::ranges::copy_if(accesses, std::back_inserter(uses),
                             [texture](const TextureAccess& access) { return access.texture == texture; });
        if (std::ranges::adjacent_find(uses, {}, &TextureAccess::pass) != uses.end())
        {
            throw std::logic_error("1つのパスが、同じテクスチャを2回宣言しています");
        }
        if (uses.empty())
        {
            continue;
        }
        // 最後に、始まりと同じ使い方へ戻す。中身が要らない物は、すぐに手放す。
        const bool isTransient = outside[texture].layout == D3D12_BARRIER_LAYOUT_UNDEFINED;
        uses.push_back({isTransient ? uses.back().pass + 1 : passCount, texture, outside[texture]});

        ResourceUse current = outside[texture];
        for (std::size_t i = 0; i < uses.size();)
        {
            // 続けて読むパスを1つにまとめる。1回のバリアで、全員が待てるようにする。
            ResourceUse next = uses[i].use;
            std::size_t end = i + 1;
            for (; end < uses.size() && CanShare(next, uses[end].use); ++end)
            {
                next.sync |= uses[end].use.sync;
                next.access |= uses[end].use.access;
            }
            if (!CanShare(current, next))
            {
                barriers.push_back({uses[i].pass, texture, current, next});
            }
            current = next;
            i = end;
        }
    }
    std::ranges::sort(barriers, {},
                      [](const PlannedBarrier& barrier)
                      {
                          const bool isRelease = barrier.after.layout == D3D12_BARRIER_LAYOUT_UNDEFINED;
                          return std::tuple(barrier.pass, isRelease ? 0 : 1, barrier.texture);
                      });
    return barriers;
}
