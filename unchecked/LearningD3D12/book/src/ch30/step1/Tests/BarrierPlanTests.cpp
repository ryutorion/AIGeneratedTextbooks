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

    TEST_METHOD(RejectsReadAndWriteInOnePass)
    {
        const std::array outside{ShaderRead};
        const std::array accesses{TextureAccess{0, 0, ComputeRead}, TextureAccess{0, 0, ComputeWrite}};
        Assert::ExpectException<std::logic_error>([&] { PlanBarriers(outside, accesses, 1); });
    }
};
