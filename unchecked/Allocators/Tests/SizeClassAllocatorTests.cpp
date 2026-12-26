#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::SizeClassAllocator;

static_assert(gmem::Allocator<SizeClassAllocator>);
static_assert(gmem::OwningAllocator<SizeClassAllocator>);

// 大きさからクラスへの対応（コンパイル時に確かめる）
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(1)] == 16);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(16)] == 16);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(17)] == 32);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(129)] == 160);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(1000)] == 1024);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(2048)] == 2048);

TEST(SizeClassMappingTest, EverySizeMapsToSmallestFittingClass)
{
    for (std::size_t size = 1; size <= SizeClassAllocator::kMaxSmallSize; ++size)
    {
        const auto index = SizeClassAllocator::ClassIndexFor(size);
        ASSERT_GE(SizeClassAllocator::kClassSizes[index], size) << size;
        if (index > 0)
        {
            ASSERT_LT(SizeClassAllocator::kClassSizes[index - 1], size) << size; // 1つ小さいクラスには入らない
        }
    }
}

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct SizeClassEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096; // 64 を超えるアライメントは TLSF に任される
    static constexpr std::size_t kCapacity = 1_MiB;    // 大きな確保（1KB は小さな確保）の目安

    SizeClassEnv()
    {
        (void)arena.Initialize({.reserveSize = 8_MiB});
        small = *arena.CreateRegion(
            {.name = "Small", .size = kCapacity, .commitPolicy = gmem::CommitPolicy::OnDemand});
        large = *arena.CreateRegion({.name = "Large", .size = 1_MiB});
        allocator.emplace(*small, *large);
    }

    SizeClassAllocator& Get()
    {
        return *allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* small = nullptr;
    gmem::ArenaRegion* large = nullptr;
    std::optional<SizeClassAllocator> allocator; // コピーもムーブもできないので、後から作る
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(SizeClass, AllocatorConformanceTest, ::testing::Types<SizeClassEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// サイズクラス固有のテスト
//------------------------------------------------------------------------------

namespace {

class SizeClassAllocatorTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 16_MiB}).has_value());
        m_small = *m_arena.CreateRegion(
            {.name = "Small", .size = 2_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        m_large = *m_arena.CreateRegion({.name = "Large", .size = 1_MiB});
        m_allocator.emplace(*m_small, *m_large);
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_small = nullptr;
    gmem::ArenaRegion* m_large = nullptr;
    std::optional<SizeClassAllocator> m_allocator;
};

} // namespace

TEST_F(SizeClassAllocatorTest, SameClassBlocksAreContiguousInOneSlab)
{
    auto* a = static_cast<std::byte*>(m_allocator->Allocate(40)); // 48 バイトのクラス
    auto* b = static_cast<std::byte*>(m_allocator->Allocate(48));
    auto* c = static_cast<std::byte*>(m_allocator->Allocate(33));

    EXPECT_EQ(b - a, 48);
    EXPECT_EQ(c - b, 48);
    EXPECT_TRUE(gmem::IsAligned(a - 64, SizeClassAllocator::kSlabSize)); // スラブの先頭 + ヘッダ 64 バイト
    EXPECT_EQ(m_allocator->SlabCount(), 1u);
}

TEST_F(SizeClassAllocatorTest, DifferentClassesUseDifferentSlabs)
{
    void* small = m_allocator->Allocate(16);
    void* medium = m_allocator->Allocate(500);
    EXPECT_NE(gmem::AlignDown(gmem::ToAddress(small), SizeClassAllocator::kSlabSize),
              gmem::AlignDown(gmem::ToAddress(medium), SizeClassAllocator::kSlabSize));
    EXPECT_EQ(m_allocator->SlabCount(), 2u);
    EXPECT_EQ(m_allocator->GetClassStats(SizeClassAllocator::ClassIndexFor(500)).usedBlocks, 1u);
}

TEST_F(SizeClassAllocatorTest, SlabsAreCommittedOnDemand)
{
    EXPECT_EQ(m_small->CommittedSize(), 0u);
    ASSERT_NE(m_allocator->Allocate(64), nullptr);
    EXPECT_GE(m_small->CommittedSize(), SizeClassAllocator::kSlabSize);
    EXPECT_LE(m_small->CommittedSize(), 2 * SizeClassAllocator::kSlabSize); // 最初の端数の分を含む
}

TEST_F(SizeClassAllocatorTest, EmptySlabIsReturnedButLastOneIsKept)
{
    // 16 バイトのクラスで、スラブ 2 枚以上分を確保する
    const std::size_t perSlab = (SizeClassAllocator::kSlabSize - 64) / 16;
    std::vector<void*> blocks;
    for (std::size_t i = 0; i < perSlab + 10; ++i)
    {
        blocks.push_back(m_allocator->Allocate(16));
    }
    const auto classIndex = SizeClassAllocator::ClassIndexFor(16);
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).slabs, 2u);

    for (void* p : blocks)
    {
        m_allocator->Deallocate(p);
    }
    // 1 枚は返され、最後の 1 枚は次の確保のために残る
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).slabs, 1u);
    EXPECT_EQ(m_allocator->FreeSlabCount(), 1u);
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).usedBlocks, 0u);

    // 返されたスラブは、別のクラスで使い回される
    ASSERT_NE(m_allocator->Allocate(1000), nullptr);
    EXPECT_EQ(m_allocator->FreeSlabCount(), 0u);
}

TEST_F(SizeClassAllocatorTest, LargeRequestsGoToTlsf)
{
    void* large = m_allocator->Allocate(10'000);
    ASSERT_NE(large, nullptr);
    EXPECT_TRUE(m_large->Contains(large));
    EXPECT_FALSE(m_small->Contains(large));
    EXPECT_TRUE(m_allocator->Owns(large));
    m_allocator->Deallocate(large);
    EXPECT_EQ(m_allocator->LargeAllocator().GetStats().usedBlocks, 0u);
}

TEST_F(SizeClassAllocatorTest, AlignedSmallRequests)
{
    void* a32 = m_allocator->Allocate(20, 32); // 32 の倍数のクラス（32）
    void* a64 = m_allocator->Allocate(70, 64); // 64 の倍数のクラス（128）
    void* a256 = m_allocator->Allocate(20, 256); // 64 を超えるアライメントは TLSF
    EXPECT_TRUE(gmem::IsAligned(a32, 32));
    EXPECT_TRUE(gmem::IsAligned(a64, 64));
    EXPECT_TRUE(gmem::IsAligned(a256, 256));
    EXPECT_TRUE(m_small->Contains(a32));
    EXPECT_TRUE(m_large->Contains(a256));
}

TEST_F(SizeClassAllocatorTest, ForeignPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* p = m_allocator->Allocate(64);
    m_allocator->Deallocate(p);
    m_allocator->Deallocate(m_allocator->Allocate(64)); // スラブを 1 枚使ったままにしておく

    gmem::test::ScopedAssertCatcher catcher;
    // スラブの範囲内でも、ヘッダの中はブロックではない
    auto* slabHeader = reinterpret_cast<std::byte*>(gmem::AlignDown(gmem::ToAddress(p), SizeClassAllocator::kSlabSize));
    m_allocator->Deallocate(slabHeader + 8);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator->GetClassStats(SizeClassAllocator::ClassIndexFor(64)).usedBlocks, 0u); // 何も変わらない
}

TEST_F(SizeClassAllocatorTest, RandomStress)
{
    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(99);

    for (std::uint32_t step = 0; step < 50'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = rng() % 20 == 0 ? 2049 + rng() % 8000 : 1 + rng() % 2048;
            void* p = m_allocator->Allocate(size);
            if (p != nullptr)
            {
                gmem::test::FillPattern(p, size, step);
                live.push_back({p, size, step});
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(live[index].ptr, live[index].size, live[index].seed)) << step;
            m_allocator->Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }
    }
    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        m_allocator->Deallocate(block.ptr);
    }
    for (std::uint32_t i = 0; i < SizeClassAllocator::kClassCount; ++i)
    {
        EXPECT_EQ(m_allocator->GetClassStats(i).usedBlocks, 0u);
        EXPECT_LE(m_allocator->GetClassStats(i).slabs, 1u); // 空のスラブは各クラス 1 枚まで
    }
    EXPECT_TRUE(m_allocator->LargeAllocator().Validate());
}
