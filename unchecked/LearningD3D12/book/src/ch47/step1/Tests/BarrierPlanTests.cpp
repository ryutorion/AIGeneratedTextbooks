#include "BarrierPlan.h"

#include <CppUnitTest.h>

#include <array>
#include <stdexcept>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(BarrierPlanTests)
{
public:
    TEST_METHOD(WriteThenRead)
    {
        // 0番のパスが描き、1番のパスが読む。
        const std::array outside{ShaderRead};
        const std::array accesses{TextureAccess{0, 0, RenderTarget}, TextureAccess{1, 0, PixelShaderRead}};
        const std::vector<PlannedBarrier> plan = PlanBarriers(outside, accesses, 2);
        Assert::AreEqual(std::size_t{2}, plan.size());
        Assert::AreEqual(0u, plan[0].pass);
        Assert::IsTrue(plan[0].before.sync == ShaderRead.sync && plan[0].after.sync == RenderTarget.sync);
        Assert::AreEqual(1u, plan[1].pass);
        Assert::IsTrue(plan[1].before.layout == RenderTarget.layout);
    }

    TEST_METHOD(ReadersShareOneBarrier)
    {
        // 1番はコンピュート、2番はピクセルシェーダーで読む。1つのバリアが、両方を待たせる。
        const std::array outside{PixelShaderRead};
        const std::array accesses{TextureAccess{0, 0, ComputeWrite}, TextureAccess{1, 0, ComputeRead},
                                  TextureAccess{2, 0, PixelShaderRead}};
        const std::vector<PlannedBarrier> plan = PlanBarriers(outside, accesses, 3);
        Assert::AreEqual(std::size_t{2}, plan.size());
        Assert::AreEqual(1u, plan[1].pass);
        Assert::IsTrue(plan[1].after.sync == (ComputeRead.sync | PixelShaderRead.sync));
    }

    TEST_METHOD(WritesNeverShare)
    {
        const std::array outside{ComputeWrite};
        const std::array accesses{TextureAccess{0, 0, ComputeWrite}, TextureAccess{1, 0, ComputeWrite}};
        Assert::AreEqual(std::size_t{3}, PlanBarriers(outside, accesses, 2).size()); // 前後のフレームとの間も含む
    }

    TEST_METHOD(ReturnsToOutside)
    {
        const std::array outside{Presentation};
        const std::array accesses{TextureAccess{3, 0, RenderTarget}};
        const std::vector<PlannedBarrier> plan = PlanBarriers(outside, accesses, 5);
        Assert::AreEqual(std::size_t{2}, plan.size());
        Assert::AreEqual(5u, plan[1].pass);
        Assert::IsTrue(plan[1].after.layout == Presentation.layout);
    }

    TEST_METHOD(SkipsUnusedPasses)
    {
        // 0番が1番の材料を作り、2番は誰も読まない画像を作る。3番が、0番の結果を画面に出す。
        const std::array accesses{
            TextureAccess{0, 0, RenderTarget}, TextureAccess{1, 0, PixelShaderRead}, TextureAccess{1, 1, RenderTarget},
            TextureAccess{2, 1, ComputeRead},  TextureAccess{2, 2, ComputeWrite},    TextureAccess{3, 1, PixelShaderRead},
            TextureAccess{3, 3, RenderTarget}};
        const std::vector<bool> needed = FindNeededPasses({false, false, false, true}, accesses, 4);
        Assert::IsTrue(needed == std::vector<bool>{true, true, false, true});
    }

    TEST_METHOD(ReleasesUnusedTexturesEarly)
    {
        // 0番のテクスチャは、1番のパスまで。1番のテクスチャは、2番のパスから。同じメモリを使えるようにする。
        const std::array outside{Unused, Unused};
        const std::array accesses{TextureAccess{0, 0, RenderTarget}, TextureAccess{1, 0, PixelShaderRead},
                                  TextureAccess{2, 1, ComputeWrite}, TextureAccess{3, 1, ComputeRead}};
        const std::vector<PlannedBarrier> plan = PlanBarriers(outside, accesses, 5);
        Assert::AreEqual(std::size_t{6}, plan.size());
        Assert::AreEqual(2u, plan[2].pass); // 手放すほうが先
        Assert::AreEqual(0u, plan[2].texture);
        Assert::AreEqual(2u, plan[3].pass);
        Assert::AreEqual(1u, plan[3].texture);
        Assert::AreEqual(4u, plan[5].pass);
    }

    TEST_METHOD(RejectsReadAndWriteInOnePass)
    {
        const std::array outside{ShaderRead};
        const std::array accesses{TextureAccess{0, 0, ComputeRead}, TextureAccess{0, 0, ComputeWrite}};
        Assert::ExpectException<std::logic_error>([&] { PlanBarriers(outside, accesses, 1); });
    }

    TEST_METHOD(KeepsPassWithoutTextures)
    {
        const std::vector<bool> needed = FindNeededPasses({true}, {}, 1);
        Assert::IsTrue(needed[0]);
    }
};
