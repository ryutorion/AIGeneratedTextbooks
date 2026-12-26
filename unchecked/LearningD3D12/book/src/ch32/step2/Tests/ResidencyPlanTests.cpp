#include "ResidencyPlan.h"

#include <CppUnitTest.h>

#include <array>
#include <cstddef>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using Indices = std::vector<std::size_t>;

TEST_CLASS(ResidencyPlanTests)
{
public:
    TEST_METHOD(LoadsInOrderUpToLimit)
    {
        const std::array states{ResidencyState{10}, ResidencyState{10}, ResidencyState{10}};
        const ResidencyPlan plan = PlanResidency(states, Indices{2, 0, 1}, 25, 0);
        Assert::IsTrue(plan.load == Indices{2, 0});
        Assert::IsTrue(plan.evict.empty());
    }

    TEST_METHOD(EvictsOldestFirst)
    {
        const std::array states{ResidencyState{10, 5, true}, ResidencyState{10, 3, true}, ResidencyState{10, 9, true},
                                ResidencyState{10}};
        const ResidencyPlan plan = PlanResidency(states, Indices{3, 2}, 30, 9);
        Assert::IsTrue(plan.evict == Indices{1}); // 1つで足りるので、0番は残す
        Assert::IsTrue(plan.load == Indices{3});
    }

    TEST_METHOD(WaitsForGpu)
    {
        // 0番は、まだGPUが使っているかもしれない。追い出せないので、読み込みも次に回す。
        const std::array states{ResidencyState{10, 8, true}, ResidencyState{10}};
        const ResidencyPlan plan = PlanResidency(states, Indices{1}, 10, 7);
        Assert::IsTrue(plan.evict.empty() && plan.load.empty());
    }

    TEST_METHOD(ShrinksWhenLimitDrops)
    {
        const std::array states{ResidencyState{10, 1, true}, ResidencyState{10, 2, true}, ResidencyState{10, 3, true}};
        const ResidencyPlan plan = PlanResidency(states, Indices{0}, 15, 3);
        Assert::IsTrue(plan.evict == Indices{1, 2}); // 0番は古いが、今使う
    }
};
