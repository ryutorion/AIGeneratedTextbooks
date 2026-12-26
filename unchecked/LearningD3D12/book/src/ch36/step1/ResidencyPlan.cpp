#include "ResidencyPlan.h"

#include <algorithm>

ResidencyPlan PlanResidency(std::span<const ResidencyState> states, std::span<const std::size_t> wanted,
                            std::uint64_t limit, std::uint64_t finishedFrame)
{
    // 大事な順に、上限まで選ぶ。
    std::vector<bool> isChosen(states.size(), false);
    std::uint64_t chosenSize = 0;
    std::size_t chosenCount = 0;
    for (; chosenCount < wanted.size(); ++chosenCount)
    {
        const std::size_t index = wanted[chosenCount];
        if (chosenSize + states[index].size > limit)
        {
            break;
        }
        chosenSize += states[index].size;
        isChosen[index] = true;
    }

    // 追い出してよい物を、長く使っていない順に並べる。
    std::uint64_t used = 0;
    std::vector<std::size_t> candidates;
    for (std::size_t i = 0; i < states.size(); ++i)
    {
        if (states[i].isResident)
        {
            used += states[i].size;
            if (!isChosen[i] && states[i].lastUsed <= finishedFrame)
            {
                candidates.push_back(i);
            }
        }
    }
    std::ranges::stable_sort(candidates, {}, [states](std::size_t i) { return states[i].lastUsed; });

    ResidencyPlan plan;
    const auto makeRoom = [&](std::uint64_t size)
    {
        while (used + size > limit && plan.evict.size() < candidates.size())
        {
            const std::size_t victim = candidates[plan.evict.size()];
            used -= states[victim].size;
            plan.evict.push_back(victim);
        }
        return used + size <= limit;
    };
    makeRoom(0); // 上限が下がったときは、何も読まなくても減らす
    for (const std::size_t index : wanted.first(chosenCount))
    {
        if (!states[index].isResident && makeRoom(states[index].size))
        {
            used += states[index].size;
            plan.load.push_back(index);
        }
    }
    return plan;
}
