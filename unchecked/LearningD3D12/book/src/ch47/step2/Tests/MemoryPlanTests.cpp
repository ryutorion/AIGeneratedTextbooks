#include "MemoryPlan.h"

#include <CppUnitTest.h>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(MemoryPlanTests)
{
public:
    TEST_METHOD(SharesAcrossTime)
    {
        // 0番と2番は、時期が重ならない。1番は、どちらとも重なる。
        const std::array requests{MemoryRequest{100, 1, 0, 1}, MemoryRequest{40, 1, 1, 2}, MemoryRequest{80, 1, 2, 3}};
        const MemoryPlan plan = PlanMemory(requests);
        Assert::AreEqual(std::uint64_t{0}, plan.offsets[0]);
        Assert::AreEqual(std::uint64_t{0}, plan.offsets[2]);
        Assert::AreEqual(std::uint64_t{100}, plan.offsets[1]);
        Assert::AreEqual(std::uint64_t{140}, plan.size);
    }

    TEST_METHOD(FillsGapAndAligns)
    {
        // 100の物の下は、時期が違うので空いている。3番は、そこに入る。
        const std::array requests{MemoryRequest{100, 1, 0, 0}, MemoryRequest{90, 1, 0, 1}, MemoryRequest{50, 64, 1, 1},
                                  MemoryRequest{30, 64, 1, 1}};
        const MemoryPlan plan = PlanMemory(requests);
        Assert::AreEqual(std::uint64_t{100}, plan.offsets[1]);
        Assert::AreEqual(std::uint64_t{0}, plan.offsets[2]);
        Assert::AreEqual(std::uint64_t{64}, plan.offsets[3]);
        Assert::AreEqual(std::uint64_t{190}, plan.size);
    }

    TEST_METHOD(NeverOverlapsInTime)
    {
        std::mt19937 random(31);
        for (int repeat = 0; repeat < 200; ++repeat)
        {
            std::vector<MemoryRequest> requests(20);
            for (MemoryRequest& request : requests)
            {
                request = {.size = random() % 1000 + 1, .alignment = std::uint64_t{1} << (random() % 8), .firstPass = random() % 10};
                request.lastPass = request.firstPass + random() % 4;
            }
            const MemoryPlan plan = PlanMemory(requests);
            for (std::size_t a = 0; a < requests.size(); ++a)
            {
                Assert::AreEqual(std::uint64_t{0}, plan.offsets[a] % requests[a].alignment);
                Assert::IsTrue(plan.offsets[a] + requests[a].size <= plan.size);
                for (std::size_t b = a + 1; b < requests.size(); ++b)
                {
                    const bool sameTime =
                        requests[a].firstPass <= requests[b].lastPass && requests[b].firstPass <= requests[a].lastPass;
                    const bool sameMemory = plan.offsets[a] < plan.offsets[b] + requests[b].size &&
                                            plan.offsets[b] < plan.offsets[a] + requests[a].size;
                    Assert::IsFalse(sameTime && sameMemory);
                }
            }
        }
    }
};
