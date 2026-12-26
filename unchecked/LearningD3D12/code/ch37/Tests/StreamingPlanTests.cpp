#include "StreamingPlan.h"

#include <CppUnitTest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using Changes = std::vector<MipChange>;

TEST_CLASS(StreamingPlanTests)
{
    static constexpr std::array<std::uint32_t, 3> Tiles{16, 4, 1}; // 段0、1、2のタイルの数

public:
    TEST_METHOD(WantsOneMipLessPerDoubledDistance)
    {
        // 幅2の面に2048画素。距離1では、画面でも2048画素になる
        Assert::AreEqual(0.0f, WantedMip(1.0f, 1024.0f, 2.0f, 2048), 0.001f);
        Assert::AreEqual(1.0f, WantedMip(2.0f, 1024.0f, 2.0f, 2048), 0.001f);
        Assert::AreEqual(2.0f, WantedMip(4.0f, 1024.0f, 2.0f, 2048), 0.001f);
        Assert::AreEqual(0.0f, WantedMip(0.1f, 1024.0f, 2.0f, 2048), 0.001f); // 近すぎても、0より細かい段はない
    }

    TEST_METHOD(LoadsCoarseMipFirst)
    {
        const std::array textures{StreamedTexture{.wantedMip = 0.0f, .residentMip = 3, .baseMip = 3}};
        const StreamingPlan plan = PlanStreaming(textures, Tiles, 100);
        Assert::IsTrue(plan.load == Changes{{0, 2}});
        Assert::IsTrue(plan.evict.empty());
    }

    TEST_METHOD(LoadsBlurriestTextureFirst)
    {
        const std::array textures{StreamedTexture{.wantedMip = 1.5f, .residentMip = 3, .baseMip = 3},
                                  StreamedTexture{.wantedMip = 0.5f, .residentMip = 3, .baseMip = 3}};
        Assert::IsTrue(PlanStreaming(textures, Tiles, 100).load == Changes{{1, 2}, {0, 2}});
    }

    TEST_METHOD(SkipsMipsFinerThanScreen)
    {
        // 段1.2が要るなら、段1と段2を混ぜて読む。段0は使わない
        const std::array textures{StreamedTexture{.wantedMip = 1.2f, .residentMip = 1, .baseMip = 3}};
        Assert::IsTrue(PlanStreaming(textures, Tiles, 100).load.empty());
    }

    TEST_METHOD(KeepsUnusedMipsWhileRoomRemains)
    {
        const std::array textures{StreamedTexture{.residentMip = 0, .baseMip = 3}};
        Assert::IsTrue(PlanStreaming(textures, Tiles, 21).evict.empty());
        Assert::IsTrue(PlanStreaming(textures, Tiles, 5).evict == Changes{{0, 0}}); // 細かい段から外す
    }

    TEST_METHOD(EvictsUnusedForWanted)
    {
        const std::array textures{StreamedTexture{.residentMip = 0, .baseMip = 3},
                                  StreamedTexture{.wantedMip = 1.0f, .residentMip = 2, .baseMip = 3}};
        const StreamingPlan plan = PlanStreaming(textures, Tiles, 22);
        Assert::IsTrue(plan.evict == Changes{{0, 0}});
        Assert::IsTrue(plan.load == Changes{{1, 1}});
    }

    TEST_METHOD(CancelsUnwantedLoad)
    {
        const std::array textures{StreamedTexture{.residentMip = 0, .baseMip = 3, .isLoading = true}};
        const StreamingPlan plan = PlanStreaming(textures, Tiles, 5);
        Assert::IsTrue(plan.cancel == std::vector<std::size_t>{0});
        Assert::IsTrue(plan.evict.empty()); // 終わるまで、場所は返せない
    }

    TEST_METHOD(WaitsForGpuBeforeReloading)
    {
        const std::array textures{StreamedTexture{.wantedMip = 0.0f, .residentMip = 3, .baseMip = 3, .isReleasing = true}};
        Assert::IsTrue(PlanStreaming(textures, Tiles, 100).load.empty());
    }

    TEST_METHOD(DoesNotCancelWantedLoad)
    {
        const std::array textures{StreamedTexture{.wantedMip = 0.0f, .residentMip = 1, .baseMip = 3, .isLoading = true}};
        const StreamingPlan plan = PlanStreaming(textures, Tiles, 100);
        Assert::IsTrue(plan.cancel.empty() && plan.load.empty());
    }
};
