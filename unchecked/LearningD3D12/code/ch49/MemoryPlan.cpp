#include "MemoryPlan.h"

#include <algorithm>
#include <cstddef>
#include <numeric>

MemoryPlan PlanMemory(std::span<const MemoryRequest> requests)
{
    // 大きい物から置く。小さい物は、残った隙間に入りやすい。
    std::vector<std::size_t> order(requests.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::ranges::greater{}, [requests](std::size_t i) { return requests[i].size; });

    MemoryPlan plan{.offsets = std::vector<std::uint64_t>(requests.size())};
    std::vector<std::size_t> placed; // 置いた物を、位置の順に並べる
    for (const std::size_t index : order)
    {
        const MemoryRequest& request = requests[index];
        const auto align = [&request](std::uint64_t offset)
        { return (offset + request.alignment - 1) / request.alignment * request.alignment; };

        // 時期が重なる物だけを避けながら、前から隙間を探す。
        std::uint64_t offset = 0;
        for (const std::size_t other : placed)
        {
            const MemoryRequest& neighbor = requests[other];
            const bool sameTime = request.firstPass <= neighbor.lastPass && neighbor.firstPass <= request.lastPass;
            if (!sameTime)
            {
                continue;
            }
            if (offset + request.size <= plan.offsets[other])
            {
                break; // この手前に収まる
            }
            offset = std::max(offset, align(plan.offsets[other] + neighbor.size));
        }
        plan.offsets[index] = offset;
        plan.size = std::max(plan.size, offset + request.size);
        placed.insert(std::ranges::upper_bound(placed, offset, {}, [&plan](std::size_t i) { return plan.offsets[i]; }),
                      index);
    }
    return plan;
}
