#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::HeapHandle;
using gmem::RelocatableHeap;

namespace {

class RelocatableHeapTest : public ::testing::Test
{
protected:
    RelocatableHeapTest() : m_buffer(64_KiB), m_heap(m_buffer.data(), m_buffer.size(), 256) {}

    std::vector<std::byte> m_buffer;
    RelocatableHeap m_heap;
};

} // namespace

TEST_F(RelocatableHeapTest, AllocateGetFree)
{
    const HeapHandle a = m_heap.Allocate(100);
    ASSERT_FALSE(a.IsNull());
    void* p = m_heap.Get(a);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, RelocatableHeap::kAlignment));
    EXPECT_GE(m_heap.SizeOf(a), 100u);

    EXPECT_TRUE(m_heap.Free(a));
    EXPECT_EQ(m_heap.Get(a), nullptr); // 解放したハンドルは無効
    EXPECT_FALSE(m_heap.Free(a));      // 二重解放は検出できる
}

TEST_F(RelocatableHeapTest, FreeingTailRewindsImmediately)
{
    const HeapHandle a = m_heap.Allocate(100);
    const HeapHandle b = m_heap.Allocate(100);
    const auto usedAfterA = m_heap.UsedBytes() / 2;
    m_heap.Free(b);
    EXPECT_EQ(m_heap.UsedBytes(), usedAfterA); // 末尾のブロックはすぐに戻る
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    m_heap.Free(a);
    EXPECT_EQ(m_heap.UsedBytes(), 0u);
}

TEST_F(RelocatableHeapTest, DefragmentMovesBlocksAndKeepsContents)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 10; ++i)
    {
        handles.push_back(m_heap.Allocate(200));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 200, i);
    }
    // 偶数番目を解放して、穴だらけにする
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }
    const auto usedBefore = m_heap.UsedBytes();
    const void* before = m_heap.Get(handles[9]);
    EXPECT_GT(m_heap.DeadBytes(), 0u);

    m_heap.DefragmentAll();

    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    EXPECT_LT(m_heap.UsedBytes(), usedBefore);
    EXPECT_NE(m_heap.Get(handles[9]), before); // ブロックは動いた
    for (std::uint32_t i = 1; i < 10; i += 2)
    {
        // ハンドルはそのまま使え、中身も保たれている
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 200, i)) << i;
    }
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(RelocatableHeapTest, AllocationFailsUntilDefragmented)
{
    // ヒープを 1KB のブロックで埋めてから、1つおきに解放する
    std::vector<HeapHandle> handles;
    for (;;)
    {
        const HeapHandle h = m_heap.Allocate(1000);
        if (h.IsNull())
        {
            break;
        }
        handles.push_back(h);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }
    // 空きの合計は十分でも、末尾に空きがないので確保できない
    EXPECT_GT(m_heap.DeadBytes(), 10'000u);
    EXPECT_TRUE(m_heap.Allocate(10'000).IsNull());

    m_heap.DefragmentAll();
    EXPECT_FALSE(m_heap.Allocate(10'000).IsNull()); // 詰めたら確保できる
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(RelocatableHeapTest, IncrementalDefragmentWithBudget)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 40; ++i)
    {
        handles.push_back(m_heap.Allocate(500));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 500, i);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }

    // 1回に 2KB まで動かす。何回かに分けて終わる
    int calls = 0;
    do
    {
        const std::size_t moved = m_heap.Defragment(2_KiB);
        EXPECT_LE(moved, 2_KiB + 512); // 予算を超えるのは、最後の1ブロック分まで
        EXPECT_TRUE(m_heap.Validate()) << calls; // 途中でも構造は正しい
        ++calls;
    } while (m_heap.IsDefragmenting());

    EXPECT_GT(calls, 1);
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    for (std::uint32_t i = 1; i < 40; i += 2)
    {
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 500, i)) << i;
    }
}

TEST_F(RelocatableHeapTest, AllocateAndFreeDuringIncrementalDefragment)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 20; ++i)
    {
        handles.push_back(m_heap.Allocate(300));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 300, i);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }

    m_heap.Defragment(1_KiB); // 途中まで
    ASSERT_TRUE(m_heap.IsDefragmenting());

    // デフラグの途中でも、確保と解放ができる
    const HeapHandle late = m_heap.Allocate(300);
    gmem::test::FillPattern(m_heap.Get(late), 300, 99);
    m_heap.Free(handles[1]); // 詰め終わった側のブロック
    m_heap.Free(handles[19]); // まだ調べていない側のブロック

    m_heap.DefragmentAll();
    EXPECT_TRUE(m_heap.Validate());
    EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(late), 300, 99));
    for (std::uint32_t i = 3; i < 19; i += 2)
    {
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 300, i)) << i;
    }
}

TEST_F(RelocatableHeapTest, PinnedBlockDoesNotMove)
{
    const HeapHandle a = m_heap.Allocate(100);
    const HeapHandle pinned = m_heap.Allocate(100);
    const HeapHandle c = m_heap.Allocate(100);
    m_heap.Free(a);

    m_heap.Pin(pinned);
    void* before = m_heap.Get(pinned);
    m_heap.DefragmentAll();
    EXPECT_EQ(m_heap.Get(pinned), before); // Pin したブロックは動かない
    EXPECT_TRUE(m_heap.Validate());
    EXPECT_GT(m_heap.DeadBytes(), 0u); // 手前の隙間は残る

    m_heap.Unpin(pinned);
    m_heap.DefragmentAll();
    EXPECT_NE(m_heap.Get(pinned), before); // Unpin すれば次のデフラグで動く
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    (void)c;
}

TEST(RelocatableHeapStressTest, RandomOperationsWithFrequentDefragment)
{
    std::vector<std::byte> buffer(1_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), 4096);

    struct Live
    {
        HeapHandle handle;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(31);

    for (std::uint32_t step = 0; step < 30'000; ++step)
    {
        const auto roll = rng() % 100;
        if (live.empty() || roll < 50)
        {
            const std::size_t size = 1 + rng() % 3000;
            HeapHandle h = heap.Allocate(size);
            if (h.IsNull())
            {
                heap.DefragmentAll(); // 空きが足りなければ詰めてから、もう一度
                h = heap.Allocate(size);
            }
            if (!h.IsNull())
            {
                gmem::test::FillPattern(heap.Get(h), size, step);
                live.push_back({h, size, step});
            }
        }
        else if (roll < 95)
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(heap.Get(live[index].handle), live[index].size, live[index].seed));
            heap.Free(live[index].handle);
            live[index] = live.back();
            live.pop_back();
        }
        else
        {
            heap.Defragment(16_KiB); // ときどき少しずつ詰める
        }
        if (step % 1000 == 0)
        {
            ASSERT_TRUE(heap.Validate()) << step;
        }
    }
    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(heap.Get(block.handle), block.size, block.seed));
    }
}
