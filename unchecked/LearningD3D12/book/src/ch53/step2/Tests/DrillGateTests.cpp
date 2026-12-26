#include "DrillGate.h"

#include <CppUnitTest.h>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace std::chrono_literals;

TEST_CLASS(DrillGateTests)
{
public:
    TEST_METHOD(WaitsAfterRecentDrill)
    {
        Assert::IsTrue(RemainingWait(10s) == 290s);
        Assert::IsTrue(RemainingWait(299s) == 1s);
        Assert::IsTrue(RemainingWait(300s) == 0s);
        Assert::IsTrue(RemainingWait(24h) == 0s);
    }

    TEST_METHOD(WaitsWhenClockWentBack)
    {
        Assert::IsTrue(RemainingWait(-100s) == 300s); // 時計が戻されても、長く待たせすぎない
    }
};
