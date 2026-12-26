#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <barrier>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>

using namespace gmem::literals;
using gmem::AtomicLinearAllocator;

static_assert(gmem::Allocator<AtomicLinearAllocator>);
static_assert(gmem::OwningAllocator<AtomicLinearAllocator>);
static_assert(gmem::ResettableAllocator<AtomicLinearAllocator>);

//------------------------------------------------------------------------------
// 共通テスト（1つのスレッド）
//------------------------------------------------------------------------------

namespace {

struct AtomicLinearEnv
{
    static constexpr bool kCanDeallocate = false;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    AtomicLinearEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        return *arena.CreateRegion({.name = "AtomicLinear", .size = kCapacity});
    }

    AtomicLinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    AtomicLinearAllocator allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(AtomicLinear, AllocatorConformanceTest, ::testing::Types<AtomicLinearEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 固有のテスト
//------------------------------------------------------------------------------

TEST(AtomicLinearAllocatorTest, SizesAreRoundedToGranularity)
{
    alignas(64) std::byte buffer[1024];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    auto* a = static_cast<std::byte*>(allocator.Allocate(1));
    auto* b = static_cast<std::byte*>(allocator.Allocate(17));
    auto* c = static_cast<std::byte*>(allocator.Allocate(8));
    EXPECT_EQ(b - a, 16); // 1 バイトでも 16 バイト進む
    EXPECT_EQ(c - b, 32); // 17 バイトは 32 バイトに切り上げ
    EXPECT_EQ(allocator.Used(), 64u);
}

TEST(AtomicLinearAllocatorTest, LargeAlignmentWastesAtMostAlignmentMinusGranularity)
{
    alignas(64) std::byte buffer[1024];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    ASSERT_NE(allocator.Allocate(16), nullptr);
    void* aligned = allocator.Allocate(16, 64);
    EXPECT_TRUE(gmem::IsAligned(aligned, 64));
    EXPECT_EQ(allocator.Used(), 16u + 16u + 48u); // 16 + (16 + 64 - 16)
}

TEST(AtomicLinearAllocatorTest, ExhaustionKeepsFailing)
{
    alignas(64) std::byte buffer[256];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    EXPECT_NE(allocator.Allocate(200), nullptr);
    EXPECT_EQ(allocator.Allocate(100), nullptr);
    EXPECT_EQ(allocator.Allocate(16), nullptr); // オフセットは容量を超えたままなので、小さくても失敗する
    EXPECT_EQ(allocator.Used(), 256u);          // 使用量は容量で止まって見える

    allocator.Reset();
    EXPECT_NE(allocator.Allocate(16), nullptr);
    EXPECT_EQ(allocator.PeakUsed(), 256u);
}

TEST(AtomicLinearAllocatorTest, ConcurrentAllocationsNeverOverlap)
{
    constexpr int kThreads = 8;
    constexpr int kPerThread = 20'000;
    std::vector<std::byte> buffer(32_MiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());

    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<std::vector<Block>> blocks(kThreads);
    std::barrier start(kThreads);

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&, t] {
            AtomicLinearAllocator::UserScope scope(allocator);
            std::mt19937 rng(static_cast<std::uint32_t>(t));
            start.arrive_and_wait(); // 全スレッドが一斉に確保を始める
            for (int i = 0; i < kPerThread; ++i)
            {
                const std::size_t size = 1 + rng() % 128;
                const std::size_t alignment = std::size_t{1} << (rng() % 7); // 1 〜 64
                void* p = allocator.Allocate(size, alignment);
                ASSERT_NE(p, nullptr);
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                const auto seed = static_cast<std::uint32_t>(t * kPerThread + i);
                gmem::test::FillPattern(p, size, seed);
                blocks[t].push_back({p, size, seed});
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }

    // すべてのスレッドが書き終わった後、どのブロックの模様も壊れていない＝重なっていない
    for (const auto& perThread : blocks)
    {
        for (const Block& block : perThread)
        {
            ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        }
    }
}

TEST(AtomicLinearAllocatorTest, ConcurrentExhaustionIsSafe)
{
    // 容量が足りなくなるまで、全スレッドで同時に確保する
    constexpr int kThreads = 8;
    std::vector<std::byte> buffer(64_KiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());
    std::atomic<std::size_t> succeeded{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&] {
            while (allocator.Allocate(64) != nullptr)
            {
                succeeded.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(succeeded.load(), 64_KiB / 64); // ちょうど容量分だけ成功し、超えた分はすべて失敗する
}

TEST(AtomicLinearAllocatorTest, LocalBuffersFromManyThreadsNeverOverlap)
{
    constexpr int kThreads = 8;
    constexpr int kPerThread = 20'000;
    std::vector<std::byte> buffer(64_MiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());

    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<std::vector<Block>> blocks(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&, t] {
            AtomicLinearAllocator::LocalBuffer local(allocator, 16 * 1024); // スレッドごとの切り出し口
            std::mt19937 rng(static_cast<std::uint32_t>(t));
            for (int i = 0; i < kPerThread; ++i)
            {
                // ときどきチャンクの 1/4 を超える大きな確保（親から直接受け取る）を混ぜる
                const std::size_t size = i % 100 == 0 ? 8000 : 1 + rng() % 128;
                const std::size_t alignment = std::size_t{1} << (rng() % 7);
                void* p = local.Allocate(size, alignment);
                ASSERT_NE(p, nullptr);
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                const auto seed = static_cast<std::uint32_t>(t * kPerThread + i);
                gmem::test::FillPattern(p, size, seed);
                blocks[t].push_back({p, size, seed});
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    for (const auto& perThread : blocks)
    {
        for (const Block& block : perThread)
        {
            ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        }
    }
}

TEST(AtomicLinearAllocatorTest, ResetWhileInUseAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(64) std::byte buffer[256];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    gmem::test::ScopedAssertCatcher catcher;
    {
        AtomicLinearAllocator::UserScope scope(allocator);
        allocator.Reset(); // 使っている途中
        EXPECT_EQ(catcher.Count(), 1);
    }
    allocator.Reset(); // 使い終わった後なら問題ない
    EXPECT_EQ(catcher.Count(), 1);
}
