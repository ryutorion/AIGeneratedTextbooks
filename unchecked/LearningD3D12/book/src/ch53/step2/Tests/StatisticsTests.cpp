#include "Statistics.h"

#include <CppUnitTest.h>

#include <stdexcept>
#include <vector>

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

    TEST_METHOD(FindsPercentile)
    {
        std::vector<double> values;
        for (int i = 100; i >= 1; --i)
        {
            values.push_back(i);
        }
        Assert::AreEqual(99.0, Percentile(values, 99.0));
        Assert::AreEqual(100.0, Percentile(values, 100.0));
        Assert::AreEqual(1.0, Percentile(values, 0.0));
        Assert::AreEqual(7.0, Percentile({7.0}, 99.0));
    }

    TEST_METHOD(RejectsEmpty)
    {
        Assert::ExpectException<std::invalid_argument>([] { Summarize({}); });
    }
};
