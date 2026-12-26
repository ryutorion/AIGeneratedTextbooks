#include "Budget.h"

#include <CppUnitTest.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
constexpr std::string_view Text = R"({"frame": 2.0, "cpu": 1.0, "vram": 100, "passes": {"影": 0.5, "シーン": 1.5}})";
}

TEST_CLASS(BudgetTests)
{
public:
    TEST_METHOD(ReadsPassesInOrder)
    {
        const Budget budget = Budget::Parse(Text);
        Assert::AreEqual(2.0, budget.frame);
        Assert::AreEqual(std::size_t{2}, budget.passes.size());
        Assert::AreEqual(std::string("影"), budget.passes[0].name);
        Assert::AreEqual(1.5, budget.passes[1].limit);
    }

    TEST_METHOD(RejectsImpossiblePlans)
    {
        Assert::ExpectException<std::runtime_error>(
            [] { Budget::Parse(R"({"frame": 1.0, "cpu": 1.0, "vram": 1, "passes": {"影": 0.6, "シーン": 0.5}})"); });
        Assert::ExpectException<std::runtime_error>(
            [] { Budget::Parse(R"({"frame": 0, "cpu": 1.0, "vram": 1, "passes": {}})"); });
    }

    TEST_METHOD(IgnoresRareSpikes)
    {
        BudgetMeter meter;
        for (int i = 0; i < 100; ++i)
        {
            meter.Add("影", i < 5 ? 9.0 : 0.4); // 100枚のうち5枚だけ遅い
        }
        const std::vector<BudgetLine> lines = meter.Compare(Budget::Parse(Text));
        Assert::AreEqual(0.4, lines[3].measured);
        Assert::IsTrue(AllMet(lines));
    }

    TEST_METHOD(ReportsForgottenPasses)
    {
        BudgetMeter meter;
        meter.Add("新しい処理", 0.1);
        const std::vector<BudgetLine> lines = meter.Compare(Budget::Parse(Text));
        Assert::AreEqual(std::string("新しい処理"), lines.back().name);
        Assert::IsFalse(AllMet(lines));
    }
};
