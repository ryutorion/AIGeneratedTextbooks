#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using Tlsf = gmem::TlsfAllocator;

static_assert(gmem::Allocator<Tlsf>);
static_assert(gmem::OwningAllocator<Tlsf>);
static_assert(gmem::ResettableAllocator<Tlsf>);

//------------------------------------------------------------------------------
// 大きさからリストの番号への対応（コンパイル時に確かめる）
//------------------------------------------------------------------------------

// 256 未満は 16 バイト刻み
static_assert(Tlsf::MapInsert(48).fl == 0 && Tlsf::MapInsert(48).sl == 3);
static_assert(Tlsf::MapInsert(240).fl == 0 && Tlsf::MapInsert(240).sl == 15);
// [256, 512) は 16 バイト刻みで 16 個のリスト
static_assert(Tlsf::MapInsert(256).fl == 1 && Tlsf::MapInsert(256).sl == 0);
static_assert(Tlsf::MapInsert(271).fl == 1 && Tlsf::MapInsert(271).sl == 0);
static_assert(Tlsf::MapInsert(272).fl == 1 && Tlsf::MapInsert(272).sl == 1);
static_assert(Tlsf::MapInsert(511).fl == 1 && Tlsf::MapInsert(511).sl == 15);
// [1024, 2048) は 64 バイト刻み
static_assert(Tlsf::MapInsert(1024).fl == 3 && Tlsf::MapInsert(1024).sl == 0);
static_assert(Tlsf::MapInsert(1088).fl == 3 && Tlsf::MapInsert(1088).sl == 1);
// 探すときは切り上げる：257 バイトは [272, 288) のリストから探す
static_assert(Tlsf::MapSearch(257).fl == 1 && Tlsf::MapSearch(257).sl == 1);
static_assert(Tlsf::MapSearch(272).fl == 1 && Tlsf::MapSearch(272).sl == 1);
static_assert(Tlsf::MapSearch(1025).fl == 3 && Tlsf::MapSearch(1025).sl == 1);

namespace {

// リスト (fl, sl) に入るブロックの最小の大きさ
std::size_t ListLowerBound(Tlsf::ListIndex index)
{
    if (index.fl == 0)
    {
        return index.sl * Tlsf::kGranularity;
    }
    const std::size_t rangeBegin = std::size_t{1} << (index.fl + Tlsf::kFLShift - 1);
    return rangeBegin + index.sl * (rangeBegin >> Tlsf::kSLLog2);
}

} // namespace

TEST(TlsfMappingTest, SearchedListAlwaysSatisfiesRequest)
{
    for (std::size_t size = Tlsf::kMinBlockSize; size < 4_MiB; size += 16)
    {
        // 探し始めるリストのどのブロックも、要求以上の大きさである
        const std::size_t lower = ListLowerBound(Tlsf::MapSearch(size));
        ASSERT_GE(lower, size) << size;
        // 切り上げによる無駄は、要求の 1/16 程度に収まる
        ASSERT_LE(lower - size, size / Tlsf::kSLCount + Tlsf::kGranularity) << size;
        // 入れるときのリストは、その大きさを含む
        ASSERT_LE(ListLowerBound(Tlsf::MapInsert(size)), size) << size;
    }
}

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct TlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    TlsfEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Tlsf", .size = kCapacity});
        allocator = Tlsf(*region);
    }

    ~TlsfEnv()
    {
        EXPECT_TRUE(allocator.Validate());
    }

    Tlsf& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    Tlsf allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Tlsf, AllocatorConformanceTest, ::testing::Types<TlsfEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// TLSF 固有のテスト
//------------------------------------------------------------------------------

namespace {

class TlsfAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[64 * 1024]{};
    Tlsf m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(TlsfAllocatorTest, StartsAsOneFreeBlock)
{
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, PrefersSmallBlockOverLargeOne)
{
    // 小さな空き（128 バイト）を作り、その後ろに大きな空きが残っている状態にする
    void* small = m_allocator.Allocate(128 - 24);
    void* separator = m_allocator.Allocate(8);
    ASSERT_NE(separator, nullptr);
    m_allocator.Deallocate(small);
    ASSERT_EQ(m_allocator.GetStats().freeBlocks, 2u);

    // 100 バイトの要求には、大きな空きを切り分けずに、ちょうど良い小さな空きが使われる（Best-Fit に近い）
    EXPECT_EQ(m_allocator.Allocate(100), small);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, CoalescesNeighbors)
{
    void* a = m_allocator.Allocate(1000);
    void* b = m_allocator.Allocate(2000);
    void* c = m_allocator.Allocate(3000);
    m_allocator.Deallocate(a);
    m_allocator.Deallocate(c);
    m_allocator.Deallocate(b);

    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_F(TlsfAllocatorTest, OverAlignedAllocation)
{
    for (std::size_t alignment = 32; alignment <= 4096; alignment *= 2)
    {
        void* p = m_allocator.Allocate(100, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
}

TEST_F(TlsfAllocatorTest, DoubleFreeIsDetectedAndIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(64);
    void* b = m_allocator.Allocate(64);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_allocator.Validate());
    m_allocator.Deallocate(b);
}

TEST_F(TlsfAllocatorTest, ReturnsNullWhenNoListIsLargeEnough)
{
    EXPECT_EQ(m_allocator.Allocate(sizeof(m_buffer)), nullptr); // ヘッダの分だけ入らない
    EXPECT_NE(m_allocator.Allocate(sizeof(m_buffer) / 2), nullptr);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST(TlsfAllocatorStressTest, RandomStress)
{
    std::vector<std::byte> memory(4_MiB);
    Tlsf allocator(memory.data(), memory.size());

    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(2025);

    for (std::uint32_t step = 0; step < 50'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            // 小さいものが多く、ときどき大きいものが混ざる
            const std::size_t size = rng() % 10 == 0 ? 1 + rng() % 65536 : 1 + rng() % 512;
            const std::size_t alignment = std::size_t{1} << (rng() % 9); // 1 〜 256
            void* p = allocator.Allocate(size, alignment);
            if (p != nullptr)
            {
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                gmem::test::FillPattern(p, size, step);
                live.push_back({p, size, step});
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(live[index].ptr, live[index].size, live[index].seed))
                << "step " << step;
            allocator.Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }
        if (step % 2000 == 0)
        {
            ASSERT_TRUE(allocator.Validate()) << "step " << step;
        }
    }

    for (const Live& block : live)
    {
        allocator.Deallocate(block.ptr);
    }
    EXPECT_EQ(allocator.GetStats().freeBlocks, 1u);
    EXPECT_TRUE(allocator.Validate());
}

TEST(TlsfRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    EXPECT_DEATH(Tlsf allocator(*region), "Upfront");
}
