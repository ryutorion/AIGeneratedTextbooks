#include "Statistics.h"

#include <CppUnitTest.h>

#include <stdexcept>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(StatisticsTests)
{
public:
    TEST_METHOD(FindsMiddleOfOddCount)
    {
        const Summary summary = Summarize({30.0, 10.0, 20.0});
        Assert::AreEqual(20.0, summary.median);
        Assert::AreEqual(10.0, summary.smallest);
        Assert::AreEqual(30.0, summary.largest);
    }

    TEST_METHOD(AveragesTwoMiddlesOfEvenCount)
    {
        Assert::AreEqual(25.0, Summarize({40.0, 10.0, 30.0, 20.0}).median);
    }

    TEST_METHOD(IgnoresOutlier)
    {
        Assert::AreEqual(11.0, Summarize({10.0, 11.0, 12.0, 9.0, 5000.0}).median); // 平均なら1008になる
    }

    TEST_METHOD(RejectsEmpty)
    {
        Assert::ExpectException<std::invalid_argument>([] { Summarize({}); });
    }
};
