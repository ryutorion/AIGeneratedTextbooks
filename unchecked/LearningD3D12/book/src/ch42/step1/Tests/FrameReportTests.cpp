#include "FrameReport.h"

#include <CppUnitTest.h>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(FrameReportTests)
{
public:
    TEST_METHOD(FindsWhatLimitsFrame)
    {
        Assert::IsTrue(FindFrameLimit({.interval = 10.0, .cpu = 9.8, .gpu = 3.0}) == FrameLimit::Cpu);
        Assert::IsTrue(FindFrameLimit({.interval = 10.0, .cpu = 1.0, .gpu = 9.7}) == FrameLimit::Gpu);
        Assert::IsTrue(FindFrameLimit({.interval = 16.7, .cpu = 1.0, .gpu = 2.0}) == FrameLimit::Wait);
    }

    TEST_METHOD(MatchesLateGpuTimeToItsFrame)
    {
        FrameRecorder recorder;
        recorder.Start(3);
        // GPUの時間は2枚遅れる。90と91は、記録を始める前のフレームの物。
        Assert::IsFalse(recorder.Add(1.0, 0.1, 90.0, 2));
        Assert::IsFalse(recorder.Add(2.0, 0.2, 91.0, 2));
        Assert::IsFalse(recorder.Add(3.0, 0.3, 10.0, 2));
        Assert::IsFalse(recorder.Add(4.0, 0.4, 20.0, 2));
        Assert::IsTrue(recorder.Add(5.0, 0.5, 30.0, 2));

        const auto samples = recorder.Samples();
        Assert::AreEqual(std::size_t{3}, samples.size());
        Assert::AreEqual(1.0, samples[0].interval);
        Assert::AreEqual(10.0, samples[0].gpu);
        Assert::AreEqual(3.0, samples[2].interval);
        Assert::AreEqual(30.0, samples[2].gpu);
        Assert::IsFalse(recorder.Add(6.0, 0.6, 40.0, 2)); // もう記録しない
    }
};
