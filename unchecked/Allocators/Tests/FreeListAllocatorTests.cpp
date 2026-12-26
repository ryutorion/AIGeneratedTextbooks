#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

using namespace gmem::literals;
using gmem::FitPolicy;

static_assert(gmem::Allocator<gmem::FreeListAllocator>);
static_assert(gmem::OwningAllocator<gmem::FreeListAllocator>);
static_assert(gmem::ResettableAllocator<gmem::FreeListAllocator>);

//------------------------------------------------------------------------------
// 共通テスト（3つの探し方それぞれで）
//------------------------------------------------------------------------------

namespace {

template <FitPolicy Policy>
struct FreeListEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    FreeListEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "FreeList", .size = kCapacity});
        allocator = gmem::FreeListAllocator(*region, Policy);
    }

    ~FreeListEnv()
    {
        EXPECT_TRUE(allocator.Validate()); // どのテストの後でも、内部の構造が壊れていないこと
    }

    gmem::FreeListAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FreeListAllocator allocator;
};

using FreeListEnvs = ::testing::Types<FreeListEnv<FitPolicy::FirstFit>, FreeListEnv<FitPolicy::NextFit>,
                                      FreeListEnv<FitPolicy::BestFit>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(FreeList, AllocatorConformanceTest, FreeListEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 値パラメータ化テスト：同じテストを3つの探し方で実行する
//------------------------------------------------------------------------------

namespace {

std::string PolicyName(const ::testing::TestParamInfo<FitPolicy>& info)
{
    switch (info.param)
    {
    case FitPolicy::FirstFit:
        return "FirstFit";
    case FitPolicy::NextFit:
        return "NextFit";
    case FitPolicy::BestFit:
        return "BestFit";
    }
    return "Unknown";
}

class FreeListAllocatorTest : public ::testing::TestWithParam<FitPolicy>
{
protected:
    alignas(64) std::byte m_buffer[4096]{};
    gmem::FreeListAllocator m_allocator{m_buffer, sizeof(m_buffer), GetParam()};
};

} // namespace

INSTANTIATE_TEST_SUITE_P(Policies, FreeListAllocatorTest,
                         ::testing::Values(FitPolicy::FirstFit, FitPolicy::NextFit, FitPolicy::BestFit), PolicyName);

TEST_P(FreeListAllocatorTest, StartsAsOneFreeBlock)
{
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.freeBytes, sizeof(m_buffer));
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, AllocationSplitsBlock)
{
    void* p = m_allocator.Allocate(100);
    ASSERT_NE(p, nullptr);

    // ヘッダ 16 + 100 + フッタ 8 = 124 → 16 の倍数に切り上げて 128 バイトのブロック
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.usedBlocks, 1u);
    EXPECT_EQ(stats.usedBytes, 128u);
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.freeBytes, sizeof(m_buffer) - 128);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, FreeingAllCoalescesIntoOneBlock)
{
    void* a = m_allocator.Allocate(100);
    void* b = m_allocator.Allocate(200);
    void* c = m_allocator.Allocate(300);

    m_allocator.Deallocate(a);
    m_allocator.Deallocate(c);
    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 2u); // a の場所と、c 以降の場所
    EXPECT_TRUE(m_allocator.Validate());

    m_allocator.Deallocate(b); // 前（a）とも後ろ（c 以降）とも結合する
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, OverAlignedAllocation)
{
    for (std::size_t alignment = 32; alignment <= 512; alignment *= 2)
    {
        void* p = m_allocator.Allocate(40, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        gmem::test::FillPattern(p, 40, 3);
        EXPECT_TRUE(m_allocator.Validate());
        m_allocator.Deallocate(p); // 転送用のヘッダをたどって、正しいブロックを解放する
    }
    EXPECT_EQ(m_allocator.GetStats().freeBytes, sizeof(m_buffer));
}

TEST_P(FreeListAllocatorTest, DoubleFreeIsDetectedAndIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(64);
    void* b = m_allocator.Allocate(64);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_allocator.Validate()); // 構造は壊れていない
    m_allocator.Deallocate(b);
}

TEST_P(FreeListAllocatorTest, ExhaustionAndRecovery)
{
    std::vector<void*> blocks;
    while (void* p = m_allocator.Allocate(100))
    {
        blocks.push_back(p);
    }
    EXPECT_EQ(blocks.size(), sizeof(m_buffer) / 128); // 128 バイトのブロックが 32 個
    EXPECT_TRUE(m_allocator.Validate());

    for (void* p : blocks)
    {
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.GetStats().largestFreeBlock, sizeof(m_buffer));
}

TEST_P(FreeListAllocatorTest, FragmentationIsMeasured)
{
    // 128 バイトのブロックを並べ、1つおきに解放すると、空きが細切れになる
    std::vector<void*> blocks;
    for (int i = 0; i < 16; ++i)
    {
        blocks.push_back(m_allocator.Allocate(100));
    }
    for (std::size_t i = 0; i < blocks.size(); i += 2)
    {
        m_allocator.Deallocate(blocks[i]);
    }

    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 9u); // 細切れの 8 個 + 末尾の残り
    EXPECT_GT(stats.Fragmentation(), 0.0);
    // 空きの合計は 1KB 以上あるが、128 バイトの空きの中に 200 バイトは入らない
    EXPECT_GT(stats.freeBytes - (sizeof(m_buffer) - 16 * 128), 1000u);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, ResetRestoresOneFreeBlock)
{
    ASSERT_NE(m_allocator.Allocate(300), nullptr);
    ASSERT_NE(m_allocator.Allocate(500), nullptr);
    m_allocator.Reset();

    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
    EXPECT_EQ(m_allocator.GetStats().usedBlocks, 0u);
    EXPECT_TRUE(m_allocator.Validate());
}

//------------------------------------------------------------------------------
// ランダムなストレステスト：確保と解放を大量に混ぜ、中身と構造が壊れないことを確かめる
//------------------------------------------------------------------------------

TEST_P(FreeListAllocatorTest, RandomStress)
{
    std::vector<std::byte> memory(1_MiB);
    gmem::FreeListAllocator allocator(memory.data(), memory.size(), GetParam());

    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(2024); // シードを固定して、失敗したときに再現できるようにする

    for (std::uint32_t step = 0; step < 20'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = 1 + rng() % 2000;
            const std::size_t alignment = std::size_t{1} << (rng() % 8); // 1 〜 128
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
                << "step " << step << " でブロックの中身が壊れています";
            allocator.Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }

        if (step % 1000 == 0)
        {
            ASSERT_TRUE(allocator.Validate()) << "step " << step;
        }
    }

    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        allocator.Deallocate(block.ptr);
    }
    EXPECT_EQ(allocator.GetStats().freeBlocks, 1u); // 全部解放すれば、1つにまとまる
    EXPECT_TRUE(allocator.Validate());
}

//------------------------------------------------------------------------------
// 探し方による違い
//------------------------------------------------------------------------------

namespace {

// 空きブロックが「大（256）、ちょうど（64）、中（128）」の順にリストに並ぶ状態を作る。
// 間に区切りのブロックを挟んで、空きどうしが結合しないようにする
struct FitScenario
{
    explicit FitScenario(FitPolicy policy) : allocator(buffer, sizeof(buffer), policy)
    {
        void* large = allocator.Allocate(256 - 24);
        separators[0] = allocator.Allocate(8);
        exact = allocator.Allocate(64 - 24);
        separators[1] = allocator.Allocate(8);
        void* medium = allocator.Allocate(128 - 24);
        separators[2] = allocator.Allocate(8);
        rest = allocator.Allocate(4096 - 256 - 64 - 128 - 3 * 48 - 24); // 残りを使い切る（ヘッダとフッタの 24 を引く）

        // リストの先頭に入るので、解放と逆の順番に並ぶ：large → exact → medium
        allocator.Deallocate(medium);
        allocator.Deallocate(exact);
        allocator.Deallocate(large);
        largeBlock = large;
    }

    alignas(64) std::byte buffer[4096]{};
    gmem::FreeListAllocator allocator;
    void* separators[3]{};
    void* exact = nullptr;
    void* rest = nullptr;
    void* largeBlock = nullptr;
};

} // namespace

TEST(FreeListFitTest, FirstFitTakesFirstLargeEnoughBlock)
{
    FitScenario scenario(FitPolicy::FirstFit);
    ASSERT_NE(scenario.rest, nullptr);
    EXPECT_EQ(scenario.allocator.Allocate(64 - 24), scenario.largeBlock); // 先頭の大きなブロックを切り分ける
}

TEST(FreeListFitTest, BestFitTakesSmallestLargeEnoughBlock)
{
    FitScenario scenario(FitPolicy::BestFit);
    ASSERT_NE(scenario.rest, nullptr);
    EXPECT_EQ(scenario.allocator.Allocate(64 - 24), scenario.exact); // ぴったりのブロックを使う
}

TEST(FreeListRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    EXPECT_DEATH(gmem::FreeListAllocator allocator(*region), "Upfront");
}
