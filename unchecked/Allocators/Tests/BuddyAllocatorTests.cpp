#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::BuddyAllocator;

static_assert(gmem::Allocator<gmem::BuddyHeap>);
static_assert(gmem::OwningAllocator<gmem::BuddyHeap>);
static_assert(gmem::ResettableAllocator<gmem::BuddyHeap>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct BuddyEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096; // 領域の先頭はページ境界なので 4096 までそろう
    static constexpr std::size_t kCapacity = 1_MiB;
    static constexpr std::size_t kMinBlock = 64;

    BuddyEnv() : metadata(BuddyAllocator::MetadataSize(kCapacity, kMinBlock))
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Buddy", .size = kCapacity});
        heap = gmem::BuddyHeap(region->Base(), region->Size(), kMinBlock, metadata.data(), metadata.size());
    }

    ~BuddyEnv()
    {
        EXPECT_TRUE(heap.Buddy().Validate());
    }

    gmem::BuddyHeap& Get()
    {
        return heap;
    }

    std::vector<std::byte> metadata;
    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::BuddyHeap heap;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Buddy, AllocatorConformanceTest, ::testing::Types<BuddyEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// BuddyAllocator（オフセットだけを管理する）
//------------------------------------------------------------------------------

namespace {

// 1KB を 64 バイト単位で管理する（order 0 〜 4）
class BuddyAllocatorTest : public ::testing::Test
{
protected:
    BuddyAllocatorTest() : m_metadata(BuddyAllocator::MetadataSize(1024, 64)), m_buddy(1024, 64, m_metadata.data(), m_metadata.size())
    {
    }

    std::vector<std::byte> m_metadata;
    BuddyAllocator m_buddy;
};

} // namespace

TEST_F(BuddyAllocatorTest, Geometry)
{
    EXPECT_EQ(m_buddy.Capacity(), 1024u);
    EXPECT_EQ(m_buddy.FreeBytes(), 1024u);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u);
    EXPECT_EQ(BuddyAllocator::MetadataSize(1024, 64), 16u * 9u); // 最小ブロック 16 個 × 9 バイト

    EXPECT_EQ(m_buddy.OrderFor(1), 0u);
    EXPECT_EQ(m_buddy.OrderFor(64), 0u);
    EXPECT_EQ(m_buddy.OrderFor(65), 1u);  // 128 バイト
    EXPECT_EQ(m_buddy.OrderFor(200), 2u); // 256 バイト
}

TEST_F(BuddyAllocatorTest, SplitCreatesOneFreeBlockPerOrder)
{
    // 最小のブロックを確保すると、1024 → 512 + 512 → 256 + 256 → ... と分割される
    EXPECT_EQ(m_buddy.AllocateOffset(10), 0u);
    for (std::uint32_t order = 0; order < 4; ++order)
    {
        EXPECT_EQ(m_buddy.FreeBlockCount(order), 1u) << order;
    }
    EXPECT_EQ(m_buddy.FreeBlockCount(4), 0u);
    EXPECT_EQ(m_buddy.FreeBytes(), 1024u - 64u);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST_F(BuddyAllocatorTest, FreeMergesBackIntoOneBlock)
{
    const auto a = m_buddy.AllocateOffset(64);
    const auto b = m_buddy.AllocateOffset(64);
    EXPECT_EQ(b, 64u); // a の相方
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 512u); // 相方 b が使用中なので、まだ結合できない
    m_buddy.DeallocateOffset(b);

    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u); // 全部結合されて元に戻る
    EXPECT_EQ(m_buddy.FreeBlockCount(4), 1u);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST_F(BuddyAllocatorTest, NeighborsThatAreNotBuddiesDoNotMerge)
{
    // [0,64) [64,128) [128,256) を確保し、[64,128) と [128,256) を解放する。
    // 2つは隣り合っているが、相方どうしではない（64 の相方は 0、128 の相方は 256）ので結合しない
    const auto a = m_buddy.AllocateOffset(64);
    const auto b = m_buddy.AllocateOffset(64);
    const auto c = m_buddy.AllocateOffset(128);
    ASSERT_EQ(c, 128u);
    m_buddy.DeallocateOffset(b);
    m_buddy.DeallocateOffset(c);

    EXPECT_EQ(m_buddy.FreeBlockCount(0), 1u); // [64,128)：相方 [0,64) の a が使用中
    EXPECT_EQ(m_buddy.FreeBlockCount(1), 1u); // [128,256)：相方 [0,128) の中の a が使用中
    EXPECT_TRUE(m_buddy.Validate());
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u);
}

TEST_F(BuddyAllocatorTest, OffsetsAreAlignedToBlockSize)
{
    const auto small = m_buddy.AllocateOffset(64);
    const auto big = m_buddy.AllocateOffset(256);
    EXPECT_EQ(small % 64, 0u);
    EXPECT_EQ(big % 256, 0u); // ブロックは自分の大きさの倍数の位置に置かれる
    EXPECT_EQ(m_buddy.AllocateOffset(10, 512), 512u); // アライメントもブロックの大きさで満たす
}

TEST_F(BuddyAllocatorTest, InternalFragmentation)
{
    const auto offset = m_buddy.AllocateOffset(65);
    EXPECT_EQ(m_buddy.BlockSizeOf(offset), 128u); // 65 バイトでも 128 バイトのブロックになる
}

TEST_F(BuddyAllocatorTest, ExhaustionReturnsInvalidOffset)
{
    for (int i = 0; i < 16; ++i)
    {
        ASSERT_NE(m_buddy.AllocateOffset(64), BuddyAllocator::kInvalidOffset);
    }
    EXPECT_EQ(m_buddy.AllocateOffset(1), BuddyAllocator::kInvalidOffset);
    EXPECT_EQ(m_buddy.AllocateOffset(2048), BuddyAllocator::kInvalidOffset);
}

TEST_F(BuddyAllocatorTest, DoubleFreeIsDetected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    const auto a = m_buddy.AllocateOffset(64);
    m_buddy.DeallocateOffset(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST(BuddyAllocatorGeometryTest, CapacityIsRoundedDownToPowerOfTwoBlocks)
{
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(1000, 64));
    BuddyAllocator buddy(1000, 64, metadata.data(), metadata.size());
    EXPECT_EQ(buddy.Capacity(), 512u); // 1000 / 64 = 15 個 → 8 個（512 バイト）に切り下げる
}

TEST(BuddyAllocatorStressTest, RandomStress)
{
    constexpr std::size_t kCapacity = 4_MiB;
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(kCapacity, 64));
    BuddyAllocator buddy(kCapacity, 64, metadata.data(), metadata.size());

    std::vector<std::uint64_t> live;
    std::mt19937 rng(77);
    for (int step = 0; step < 30'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = 1 + rng() % 20'000;
            const auto offset = buddy.AllocateOffset(size);
            if (offset != BuddyAllocator::kInvalidOffset)
            {
                ASSERT_GE(buddy.BlockSizeOf(offset), size);
                ASSERT_EQ(offset % buddy.BlockSizeOf(offset), 0u);
                live.push_back(offset);
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            buddy.DeallocateOffset(live[index]);
            live[index] = live.back();
            live.pop_back();
        }
        if (step % 1000 == 0)
        {
            ASSERT_TRUE(buddy.Validate()) << step;
        }
    }
    for (const auto offset : live)
    {
        buddy.DeallocateOffset(offset);
    }
    EXPECT_EQ(buddy.LargestFreeBlock(), kCapacity);
    EXPECT_TRUE(buddy.Validate());
}

//------------------------------------------------------------------------------
// ゲームでの使い方：GPU のメモリのように、CPU から触れない資源を管理する
//------------------------------------------------------------------------------

TEST(BuddyAllocatorUsageTest, ManagesMemoryItNeverTouches)
{
    // 1GB の「ビデオメモリ」のオフセットを管理する。サイドテーブルは約 144KB（最小ブロック 64KB × 16384 個 × 9 バイト）
    constexpr std::size_t kVideoMemory = 1_GiB;
    constexpr std::size_t kMinBlock = 64_KiB; // GPU のメモリのページの大きさを想定
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(kVideoMemory, kMinBlock));
    BuddyAllocator vram(kVideoMemory, kMinBlock, metadata.data(), metadata.size());

    const auto texture4k = vram.AllocateOffset(4096 * 4096 * 4); // 64MB
    const auto texture1k = vram.AllocateOffset(1024 * 1024 * 4); // 4MB
    const auto vertexBuffer = vram.AllocateOffset(300_KiB);      // 512KB のブロックになる
    ASSERT_NE(texture4k, BuddyAllocator::kInvalidOffset);
    ASSERT_NE(texture1k, BuddyAllocator::kInvalidOffset);
    ASSERT_NE(vertexBuffer, BuddyAllocator::kInvalidOffset);

    // オフセットは、そのまま GPU のヒープの中の位置として使える（大きさの倍数にそろっている）
    EXPECT_EQ(texture4k % (64_MiB), 0u);
    EXPECT_EQ(vram.BlockSizeOf(vertexBuffer), 512_KiB);

    vram.DeallocateOffset(texture1k);
    vram.DeallocateOffset(texture4k);
    vram.DeallocateOffset(vertexBuffer);
    EXPECT_EQ(vram.LargestFreeBlock(), kVideoMemory);
}
