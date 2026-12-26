#include "WorkerPool.h"

#include <CppUnitTest.h>

#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(WorkerPoolTests)
{
public:
    TEST_METHOD(RunsEachJobOnce)
    {
        for (const std::size_t threadCount : {0, 1, 7})
        {
            WorkerPool pool(threadCount);
            for (int repeat = 0; repeat < 200; ++repeat)
            {
                std::vector<std::atomic<int>> runs(13);
                pool.Run(runs.size(), [&](std::size_t i) { ++runs[i]; });
                Assert::IsTrue(std::ranges::all_of(runs, [](const std::atomic<int>& count) { return count == 1; }));
            }
        }
    }

    TEST_METHOD(RethrowsAfterFinishing)
    {
        WorkerPool pool(3);
        std::atomic<int> finished = 0;
        const auto job = [&](std::size_t i)
        {
            ++finished;
            if (i == 2)
            {
                throw std::runtime_error("2番の失敗");
            }
        };
        Assert::ExpectException<std::runtime_error>([&] { pool.Run(8, job); });
        Assert::AreEqual(8, finished.load());

        pool.Run(1, [&](std::size_t) { ++finished; }); // 失敗した後も使える
        Assert::AreEqual(9, finished.load());
    }
};
