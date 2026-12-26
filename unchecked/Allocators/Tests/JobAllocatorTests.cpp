#include "TestUtil.h"

#include "gmem/JobSystem.h"
#include "gmem/MemoryArena.h"
#include "gmem/PerWorkerAllocators.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

using namespace gmem::literals;

//------------------------------------------------------------------------------
// JobSystem
//------------------------------------------------------------------------------

TEST(JobSystemTest, ParallelForVisitsEveryIndexOnce)
{
    gmem::JobSystem jobs(4);
    std::vector<std::atomic<int>> visits(10'000);
    std::atomic<std::uint32_t> maxWorker{0};

    jobs.ParallelFor(visits.size(), 100, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
        for (std::size_t i = begin; i < end; ++i)
        {
            visits[i].fetch_add(1);
        }
        std::uint32_t seen = maxWorker.load();
        while (worker > seen && !maxWorker.compare_exchange_weak(seen, worker))
        {
        }
    });

    for (const auto& v : visits)
    {
        ASSERT_EQ(v.load(), 1);
    }
    EXPECT_LT(maxWorker.load(), 4u); // ワーカーの番号は 0 〜 3
}

TEST(JobSystemTest, CanRunManyRounds)
{
    gmem::JobSystem jobs(8);
    for (int round = 0; round < 200; ++round)
    {
        std::atomic<std::size_t> sum{0};
        jobs.ParallelFor(1000, 10, [&](std::size_t begin, std::size_t end, std::uint32_t) {
            std::size_t local = 0;
            for (std::size_t i = begin; i < end; ++i)
            {
                local += i;
            }
            sum.fetch_add(local);
        });
        ASSERT_EQ(sum.load(), 1000u * 999u / 2u) << round;
    }
}

//------------------------------------------------------------------------------
// PerWorkerFrameAllocator と WorkerScratch
//------------------------------------------------------------------------------

namespace {

class JobAllocatorTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
        m_frameRegion = *m_arena.CreateRegion({.name = "WorkerFrames", .size = 8_MiB});
        m_scratchRegion = *m_arena.CreateRegion({.name = "WorkerScratch", .size = 4_MiB});
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_frameRegion = nullptr;
    gmem::ArenaRegion* m_scratchRegion = nullptr;
};

} // namespace

TEST_F(JobAllocatorTest, EachWorkerHasItsOwnSlice)
{
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, 4);
    std::set<std::uintptr_t> pages;
    for (std::uint32_t w = 0; w < 4; ++w)
    {
        void* p = frames.ForWorker(w).Allocate(64);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(m_frameRegion->Contains(p));
        pages.insert(gmem::AlignDown(gmem::ToAddress(p), 4096));
    }
    EXPECT_EQ(pages.size(), 4u); // ワーカーごとに別のページから確保される
}

TEST_F(JobAllocatorTest, FrameDataSurvivesOneFrame)
{
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, 2); // ダブルバッファ
    auto* value = static_cast<int*>(frames.ForWorker(1).Allocate(sizeof(int)));
    *value = 7;
    frames.BeginFrame();
    EXPECT_TRUE(frames.ForWorker(1).Owns(value)); // 次のフレームでも読める
    EXPECT_EQ(*value, 7);
    frames.BeginFrame();
    EXPECT_FALSE(frames.ForWorker(1).Owns(value)); // 2フレーム後には捨てられる
}

TEST_F(JobAllocatorTest, JobsWriteResultsThatMainThreadReadsNextFrame)
{
    // 毎フレーム、ジョブが結果をワーカーごとのフレームアロケータに書き、
    // メインスレッドは次のフレームでその結果を読む（ダブルバッファなので、まだ生きている）
    constexpr std::uint32_t kWorkers = 4;
    constexpr std::size_t kItems = 1000;
    gmem::JobSystem jobs(kWorkers);
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, kWorkers);
    gmem::WorkerScratch scratch(*m_scratchRegion, kWorkers);

    std::vector<const std::uint64_t*> previousResults(kItems, nullptr);
    std::vector<const std::uint64_t*> results(kItems, nullptr);

    for (std::uint64_t frame = 0; frame < 50; ++frame)
    {
        frames.BeginFrame();
        jobs.ParallelFor(kItems, 16, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
            // ジョブの中だけの一時データは、スクラッチをスコープで使う
            gmem::LinearScope scope(scratch.ForWorker(worker));
            auto* temp = static_cast<std::uint64_t*>(scratch.ForWorker(worker).Allocate(256 * sizeof(std::uint64_t)));
            std::iota(temp, temp + 256, frame);

            for (std::size_t i = begin; i < end; ++i)
            {
                // 結果は、次のフレームまで残るフレームのメモリに書く
                auto* out = static_cast<std::uint64_t*>(frames.ForWorker(worker).Allocate(sizeof(std::uint64_t)));
                *out = temp[i % 256] + i;
                results[i] = out;
            }
        });

        // 前のフレームの結果を確かめる
        if (frame > 0)
        {
            for (std::size_t i = 0; i < kItems; ++i)
            {
                ASSERT_EQ(*previousResults[i], (frame - 1) + i % 256 + i) << "frame " << frame << " item " << i;
            }
        }
        previousResults.swap(results);
    }

    // スコープで巻き戻されたので、スクラッチは使い終わると空になっている
    for (std::uint32_t w = 0; w < kWorkers; ++w)
    {
        EXPECT_EQ(scratch.ForWorker(w).Used(), 0u);
    }
    EXPECT_GT(scratch.PeakUsed(), 0u);
}
