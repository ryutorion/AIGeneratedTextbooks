#include "AllocatorConformance.h"
#include "MultiThreadStress.h"

#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <mutex>

using namespace gmem::literals;

template <class Lock>
using SafeTlsf = gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock>;

static_assert(gmem::Allocator<SafeTlsf<gmem::SrwLock>>);
static_assert(gmem::OwningAllocator<SafeTlsf<gmem::SrwLock>>);
static_assert(gmem::ResettableAllocator<SafeTlsf<gmem::SrwLock>>);
// 包むアロケータが Reset を持たなければ、ThreadSafeAllocator も持たない
static_assert(!gmem::ResettableAllocator<gmem::ThreadSafeAllocator<gmem::SizeClassAllocator>>);

//------------------------------------------------------------------------------
// 共通テスト（1つのスレッドでも、包む前と同じ契約を守る）
//------------------------------------------------------------------------------

namespace {

struct SafeTlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    SafeTlsfEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        return *arena.CreateRegion({.name = "SafeTlsf", .size = kCapacity});
    }

    SafeTlsf<gmem::SrwLock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    SafeTlsf<gmem::SrwLock> allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(ThreadSafeTlsf, AllocatorConformanceTest, ::testing::Types<SafeTlsfEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 複数のスレッドからのストレステスト（ロックの種類ごと）
//------------------------------------------------------------------------------

namespace {

template <class Lock>
class ThreadSafeAllocatorStressTest : public ::testing::Test
{
};

using LockTypes = ::testing::Types<gmem::MutexLock, gmem::SrwLock, gmem::SpinLockPolicy>;

} // namespace

TYPED_TEST_SUITE(ThreadSafeAllocatorStressTest, LockTypes);

TYPED_TEST(ThreadSafeAllocatorStressTest, ConcurrentAllocateAndFree)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 64_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Tlsf", .size = 32_MiB});
    SafeTlsf<TypeParam> allocator(*region);

    const auto result = gmem::test::RunMultiThreadStress(allocator);

    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
    EXPECT_GT(result.crossThreadFrees, 0u);
    // 全部解放されたので、TLSF は1つの空きブロックに戻っている
    EXPECT_TRUE(allocator.WithLock([](gmem::TlsfAllocator& tlsf) { return tlsf.Validate(); }));
    EXPECT_EQ(allocator.UnsafeGet().GetStats().freeBlocks, 1u);
}

TEST(ThreadSafeAllocatorTest, WrapsNonMovableAllocator)
{
    // SizeClassAllocator はムーブできないが、引数を渡して中で作れる
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 64_MiB}).has_value());
    gmem::ArenaRegion* small = *arena.CreateRegion({.name = "Small", .size = 16_MiB});
    gmem::ArenaRegion* large = *arena.CreateRegion({.name = "Large", .size = 16_MiB});
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator> allocator(*small, *large);

    const auto result = gmem::test::RunMultiThreadStress(allocator, {.maxSize = 4096});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
}

//------------------------------------------------------------------------------
// ShardedAllocator
//------------------------------------------------------------------------------

namespace {

constexpr std::size_t kShards = 4;
constexpr const char* kShardNames[kShards] = {"Shard0", "Shard1", "Shard2", "Shard3"};
using ShardedTlsf = gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards>;

} // namespace

static_assert(gmem::OwningAllocator<ShardedTlsf>);

TEST(ShardedAllocatorTest, ConcurrentAllocateAndFreeAcrossShards)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 128_MiB}).has_value());
    ShardedTlsf allocator([&](std::size_t i) {
        return gmem::TlsfAllocator(**arena.CreateRegion({.name = kShardNames[i], .size = 16_MiB}));
    });

    const auto result = gmem::test::RunMultiThreadStress(allocator, {.crossThreadPercent = 30});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
    for (std::size_t i = 0; i < kShards; ++i)
    {
        EXPECT_TRUE(allocator.UnsafeShard(i).Validate());
        EXPECT_EQ(allocator.UnsafeShard(i).GetStats().usedBlocks, 0u) << i;
    }
}

TEST(ShardedAllocatorTest, FallsBackToOtherShardsWhenFull)
{
    std::vector<std::byte> buffers[kShards];
    for (auto& buffer : buffers)
    {
        buffer.resize(4_KiB);
    }
    ShardedTlsf allocator([&](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); });

    // 1つのスレッドから、1つのシャードの容量を超えて確保する
    std::vector<void*> blocks;
    for (int i = 0; i < 12; ++i)
    {
        void* p = allocator.Allocate(1000);
        ASSERT_NE(p, nullptr) << i;
        blocks.push_back(p);
    }
    for (void* p : blocks)
    {
        allocator.Deallocate(p);
    }
}
