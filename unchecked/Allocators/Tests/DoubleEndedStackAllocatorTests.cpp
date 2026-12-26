#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/DoubleEndedStackAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <utility>

using namespace gmem::literals;
using gmem::StackEnd;

using View = gmem::DoubleEndedStackAllocator::View;
static_assert(gmem::Allocator<View>);
static_assert(gmem::OwningAllocator<View>);
static_assert(gmem::ResettableAllocator<View>);

//------------------------------------------------------------------------------
// 共通テスト：下の端と上の端を、それぞれ普通のアロケータとしてテストする
//------------------------------------------------------------------------------

namespace {

template <StackEnd End>
struct DoubleEndedEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    DoubleEndedEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "DoubleEnded", .size = kCapacity});
        allocator = gmem::DoubleEndedStackAllocator(*region);
    }

    View& Get()
    {
        return view;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DoubleEndedStackAllocator allocator;
    View view{allocator, End};
};

using DoubleEndedEnvs = ::testing::Types<DoubleEndedEnv<StackEnd::Lower>, DoubleEndedEnv<StackEnd::Upper>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(DoubleEnded, AllocatorConformanceTest, DoubleEndedEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// ダブルエンドスタック固有のテスト
//------------------------------------------------------------------------------

namespace {

class DoubleEndedStackTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::DoubleEndedStackAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(DoubleEndedStackTest, StacksGrowTowardEachOther)
{
    auto* lower1 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Lower, 16));
    auto* lower2 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Lower, 16));
    auto* upper1 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 16));
    auto* upper2 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 16));

    EXPECT_EQ(lower1, m_buffer);                      // 下は先頭から
    EXPECT_GT(lower2, lower1);                        // 上へ伸びる
    EXPECT_EQ(upper1, m_buffer + sizeof(m_buffer) - 16); // 上は末尾から
    EXPECT_LT(upper2, upper1);                        // 下へ伸びる
    EXPECT_LT(lower2, upper2);
}

TEST_F(DoubleEndedStackTest, UsageIsTrackedPerEnd)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 16), nullptr);
    ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 32), nullptr);

    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 16u + gmem::DoubleEndedStackAllocator::kFooterSize);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 32u + gmem::DoubleEndedStackAllocator::kFooterSize);
    EXPECT_EQ(m_allocator.Remaining(),
              sizeof(m_buffer) - m_allocator.Used(StackEnd::Lower) - m_allocator.Used(StackEnd::Upper));
}

TEST_F(DoubleEndedStackTest, UpperAllocationsAreAligned)
{
    for (std::size_t alignment = 1; alignment <= 128; alignment *= 2)
    {
        void* p = m_allocator.Allocate(StackEnd::Upper, 5, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment)) << alignment;
    }
}

TEST_F(DoubleEndedStackTest, FreeSpaceIsSharedByBothEnds)
{
    // 片方だけで、ほぼ全体を使える
    void* big = m_allocator.Allocate(StackEnd::Upper, 900, 8);
    ASSERT_NE(big, nullptr);
    m_allocator.Deallocate(StackEnd::Upper, big);
    EXPECT_NE(m_allocator.Allocate(StackEnd::Lower, 900, 8), nullptr);
}

TEST_F(DoubleEndedStackTest, CollisionFailsWithoutChangingState)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 500, 8), nullptr);
    ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 400, 8), nullptr);
    const auto lowerUsed = m_allocator.Used(StackEnd::Lower);
    const auto upperUsed = m_allocator.Used(StackEnd::Upper);

    // 下は 528 バイト（ブロック 500 + 詰め物 4 + フッタ 24）、上は 424 バイト使っているので、残りは 72 バイト。
    // ブロックとフッタが入らなければ失敗する
    EXPECT_EQ(m_allocator.Allocate(StackEnd::Lower, 60, 8), nullptr);
    EXPECT_EQ(m_allocator.Allocate(StackEnd::Upper, 60, 8), nullptr);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), lowerUsed);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), upperUsed);

    // 入る大きさなら、どちらからでも確保できる
    EXPECT_NE(m_allocator.Allocate(StackEnd::Upper, 40, 8), nullptr);
}

TEST_F(DoubleEndedStackTest, EachEndIsIndependentLifo)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    // 確保した全体の順番では lower が先だが、端ごとに LIFO なので lower を先に解放してよい
    m_allocator.Deallocate(StackEnd::Lower, lower);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 0u);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));

    m_allocator.Deallocate(StackEnd::Upper, upper);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
}

TEST_F(DoubleEndedStackTest, OwnsDistinguishesEnds)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    EXPECT_TRUE(m_allocator.Owns(StackEnd::Lower, lower));
    EXPECT_FALSE(m_allocator.Owns(StackEnd::Upper, lower));
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));
    EXPECT_FALSE(m_allocator.Owns(StackEnd::Lower, upper));
    EXPECT_TRUE(m_allocator.Owns(lower));
    EXPECT_TRUE(m_allocator.Owns(upper));
    EXPECT_FALSE(m_allocator.Owns(m_buffer + 512)); // 間の空き
}

TEST_F(DoubleEndedStackTest, WrongEndDeallocateAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);
    const auto used = m_allocator.Used(StackEnd::Upper);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(StackEnd::Lower, upper); // 上のブロックを下で解放しようとした
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), used);
}

TEST(DoubleEndedStackDeathTest, NonLifoDeallocateAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[512];
    gmem::DoubleEndedStackAllocator allocator(buffer, sizeof(buffer));
    void* a = allocator.Allocate(StackEnd::Upper, 16);
    ASSERT_NE(allocator.Allocate(StackEnd::Upper, 16), nullptr);

    EXPECT_DEATH(allocator.Deallocate(StackEnd::Upper, a), "LIFO");
}

TEST_F(DoubleEndedStackTest, ResetOneEndKeepsTheOther)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 64), nullptr);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    m_allocator.Reset(StackEnd::Lower);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 0u);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));

    m_allocator.ResetAll();
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
    EXPECT_EQ(m_allocator.Remaining(), sizeof(m_buffer));
}

TEST_F(DoubleEndedStackTest, ScopeRewindsOnlyItsEnd)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    const auto lowerUsed = m_allocator.Used(StackEnd::Lower);
    {
        gmem::DoubleEndedStackScope temporary(m_allocator, StackEnd::Upper);
        ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 200), nullptr);
        ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 32), nullptr); // 下は巻き戻されない
    }
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
    EXPECT_GT(m_allocator.Used(StackEnd::Lower), lowerUsed);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Lower, lower));
}

TEST_F(DoubleEndedStackTest, PeakUsedCountsBothEnds)
{
    void* a = m_allocator.Allocate(StackEnd::Lower, 100, 8);
    void* b = m_allocator.Allocate(StackEnd::Upper, 200, 8);
    const auto peak = m_allocator.Used(StackEnd::Lower) + m_allocator.Used(StackEnd::Upper);
    m_allocator.Deallocate(StackEnd::Upper, b);
    m_allocator.Deallocate(StackEnd::Lower, a);

    EXPECT_EQ(m_allocator.PeakUsed(), peak);
}

TEST_F(DoubleEndedStackTest, DebugFillOnUpperDeallocate)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 32));
    EXPECT_EQ(p[0], gmem::kAllocatedFill);
    m_allocator.Deallocate(StackEnd::Upper, p);
    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
    EXPECT_EQ(gmem::test::PeekFreed(p, 31), gmem::kFreedFill);
#endif
}

TEST_F(DoubleEndedStackTest, ViewWorksThroughIAllocator)
{
    View upper = m_allocator.GetView(StackEnd::Upper);
    gmem::AllocatorAdapter adapter(upper, "Temporary");
    gmem::IAllocator& allocator = adapter;

    void* p = allocator.Allocate(64);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, p));
    allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
}

TEST(DoubleEndedStackRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});

    EXPECT_DEATH(gmem::DoubleEndedStackAllocator allocator(*region), "CommittedSize");
}

//------------------------------------------------------------------------------
// ゲームでの使い方：永続データを下に、ロード中の一時データを上に積む
//------------------------------------------------------------------------------

TEST(DoubleEndedStackUsageTest, LevelLoadWithTemporaryData)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 16_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Level", .size = 4_MiB});
    gmem::DoubleEndedStackAllocator level(*region);

    for (int asset = 0; asset < 8; ++asset)
    {
        // 一時データ（ファイルの中身）を上に確保し、それを解析した結果を下に残す
        gmem::DoubleEndedStackScope fileScope(level, StackEnd::Upper);
        void* file = level.Allocate(StackEnd::Upper, 256_KiB);
        ASSERT_NE(file, nullptr);
        void* parsed = level.Allocate(StackEnd::Lower, 64_KiB);
        ASSERT_NE(parsed, nullptr);
    } // ファイルの中身は、アセットごとに捨てられる

    EXPECT_EQ(level.Used(StackEnd::Upper), 0u);
    // 永続データは 8 × 64KB だけ。一時データの領域は使い回された
    EXPECT_LT(level.Used(StackEnd::Lower), 8 * 64_KiB + 8 * 64);
    EXPECT_LT(level.PeakUsed(), 8 * 64_KiB + 256_KiB + 1_KiB);
}
