#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"

#include <gtest/gtest.h>

#include <utility>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::StackAllocator>);
static_assert(gmem::OwningAllocator<gmem::StackAllocator>);
static_assert(gmem::ResettableAllocator<gmem::StackAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

template <gmem::CommitPolicy Policy>
struct StackEnv
{
    static constexpr bool kCanDeallocate = true; // LIFO の順番なら個別に解放できる
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    StackEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Stack", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::StackAllocator(*region);
    }

    gmem::StackAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::StackAllocator allocator;
};

using StackEnvs = ::testing::Types<StackEnv<gmem::CommitPolicy::Upfront>, StackEnv<gmem::CommitPolicy::OnDemand>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Stack, AllocatorConformanceTest, StackEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// スタックアロケータ固有のテスト
//------------------------------------------------------------------------------

namespace {

class StackAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::StackAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(StackAllocatorTest, FooterFollowsEachBlock)
{
    ASSERT_NE(m_allocator.Allocate(16, 16), nullptr);
    // ブロック 16 バイト + フッタ 24 バイト
    EXPECT_EQ(m_allocator.Used(), 16u + gmem::StackAllocator::kFooterSize);
}

TEST_F(StackAllocatorTest, LifoDeallocateRestoresUsage)
{
    void* a = m_allocator.Allocate(100);
    const auto usedAfterA = m_allocator.Used();
    void* b = m_allocator.Allocate(200);
    void* c = m_allocator.Allocate(50);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(m_allocator.Top(), c);

    m_allocator.Deallocate(c);
    EXPECT_EQ(m_allocator.Top(), b);
    m_allocator.Deallocate(b);
    EXPECT_EQ(m_allocator.Top(), a);
    EXPECT_EQ(m_allocator.Used(), usedAfterA);

    m_allocator.Deallocate(a);
    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u);
}

TEST_F(StackAllocatorTest, FreedMemoryIsReused)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    void* b = m_allocator.Allocate(200);
    m_allocator.Deallocate(b);

    EXPECT_EQ(m_allocator.Allocate(200), b); // 解放した場所がそのまま使われる
}

TEST_F(StackAllocatorTest, NonLifoDeallocateAssertsAndIsIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(100);
    void* b = m_allocator.Allocate(100);
    const auto used = m_allocator.Used();

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a); // 一番上は b なので誤り
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator.Used(), used); // 何も解放されない
    EXPECT_EQ(m_allocator.Top(), b);
}

TEST(StackAllocatorDeathTest, NonLifoDeallocateAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[512];
    gmem::StackAllocator allocator(buffer, sizeof(buffer));
    void* a = allocator.Allocate(16);
    ASSERT_NE(allocator.Allocate(16), nullptr);

    EXPECT_DEATH(allocator.Deallocate(a), "LIFO");
}

TEST_F(StackAllocatorTest, DoubleFreeAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(16);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a); // スタックは空なので誤り
    EXPECT_EQ(catcher.Count(), 1);
}

TEST_F(StackAllocatorTest, FailsWhenFooterDoesNotFit)
{
    // ブロックは入るがフッタが入らない大きさ
    const std::size_t size = sizeof(m_buffer) - gmem::StackAllocator::kFooterSize + 8;
    EXPECT_EQ(m_allocator.Allocate(size, 8), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u); // 確保は取り消されている

    // フッタまでちょうど入る大きさなら成功する
    EXPECT_NE(m_allocator.Allocate(size - 8, 8), nullptr);
    EXPECT_EQ(m_allocator.Remaining(), 0u);
}

TEST_F(StackAllocatorTest, AlignedBlocks)
{
    for (std::size_t alignment = 1; alignment <= 256; alignment *= 2)
    {
        void* p = m_allocator.Allocate(3, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
    }
}

TEST_F(StackAllocatorTest, MarkerRewindsSeveralBlocksAtOnce)
{
    void* a = m_allocator.Allocate(64);
    const auto marker = m_allocator.GetMarker();
    ASSERT_NE(m_allocator.Allocate(64), nullptr);
    ASSERT_NE(m_allocator.Allocate(64), nullptr);

    m_allocator.RewindTo(marker);
    EXPECT_EQ(m_allocator.Top(), a);
    m_allocator.Deallocate(a); // 巻き戻した後も LIFO で解放できる
    EXPECT_EQ(m_allocator.Used(), 0u);
}

TEST_F(StackAllocatorTest, ScopeRewindsOnExit)
{
    void* a = m_allocator.Allocate(64);
    {
        gmem::StackScope scope(m_allocator);
        ASSERT_NE(m_allocator.Allocate(128), nullptr);
        ASSERT_NE(m_allocator.Allocate(128), nullptr);
    }
    EXPECT_EQ(m_allocator.Top(), a);
}

TEST_F(StackAllocatorTest, ResetEmptiesStack)
{
    void* a = m_allocator.Allocate(64);
    ASSERT_NE(a, nullptr);
    m_allocator.Reset();

    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u);
    EXPECT_FALSE(m_allocator.Owns(a));
}

TEST_F(StackAllocatorTest, DebugFillOnDeallocate)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    m_allocator.Deallocate(p);
    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
    EXPECT_EQ(gmem::test::PeekFreed(p, 31), gmem::kFreedFill);
#endif
}

TEST_F(StackAllocatorTest, MoveTransfersState)
{
    void* a = m_allocator.Allocate(64);
    gmem::StackAllocator moved = std::move(m_allocator);

    EXPECT_EQ(moved.Top(), a);
    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Allocate(1), nullptr);
    moved.Deallocate(a);
    EXPECT_EQ(moved.Used(), 0u);
}

//------------------------------------------------------------------------------
// ゲームでの使い方：レベルのロード
//------------------------------------------------------------------------------

TEST(StackAllocatorUsageTest, LevelLoadWithTemporaryData)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 16_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Level", .size = 4_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    gmem::StackAllocator level(*region);

    // レベルが終わるまで残るデータ
    void* geometry = level.Allocate(1_MiB);
    ASSERT_NE(geometry, nullptr);

    {
        // ロード中だけ使う一時データ（ファイルの読み込みバッファなど）
        gmem::StackScope loading(level);
        ASSERT_NE(level.Allocate(2_MiB), nullptr);
    }
    EXPECT_EQ(level.Top(), geometry); // 一時データは消えている

    // ナビメッシュなど、続けて残すデータ
    void* navMesh = level.Allocate(512_KiB);
    ASSERT_NE(navMesh, nullptr);

    // アンロード：まとめて捨て、物理メモリを返す
    level.Reset();
    level.TrimCommitted();
    EXPECT_EQ(region->CommittedSize(), 0u);
}
