#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <limits>
#include <utility>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::LinearAllocator>);
static_assert(gmem::OwningAllocator<gmem::LinearAllocator>);
static_assert(gmem::ResettableAllocator<gmem::LinearAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

// アリーナの領域を管理するリニアアロケータの環境
template <gmem::CommitPolicy Policy>
struct LinearEnv
{
    static constexpr bool kCanDeallocate = false;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    LinearEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Linear", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::LinearAllocator(*region);
    }

    gmem::LinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::LinearAllocator allocator;
};

using LinearUpfrontEnv = LinearEnv<gmem::CommitPolicy::Upfront>;
using LinearOnDemandEnv = LinearEnv<gmem::CommitPolicy::OnDemand>;

// マクロの引数に Types<A, B> を直接書くと、カンマで引数が分かれてしまうので別名を付ける
using LinearEnvs = ::testing::Types<LinearUpfrontEnv, LinearOnDemandEnv>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Linear, AllocatorConformanceTest, LinearEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// バッファを管理するリニアアロケータのテスト
//------------------------------------------------------------------------------

namespace {

class LinearAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::LinearAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST(LinearAllocatorDefaultTest, DefaultConstructedReturnsNull)
{
    gmem::LinearAllocator allocator;
    EXPECT_EQ(allocator.Capacity(), 0u);
    EXPECT_EQ(allocator.Allocate(1), nullptr);
}

TEST_F(LinearAllocatorTest, AllocationsAreContiguous)
{
    auto* a = static_cast<std::byte*>(m_allocator.Allocate(16, 16));
    auto* b = static_cast<std::byte*>(m_allocator.Allocate(16, 16));
    auto* c = static_cast<std::byte*>(m_allocator.Allocate(32, 16));

    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, a + 16); // 確保した順に、隙間なく並ぶ
    EXPECT_EQ(c, b + 16);
    EXPECT_EQ(m_allocator.Used(), 64u);
}

TEST_F(LinearAllocatorTest, PaddingIsInsertedForAlignment)
{
    void* a = m_allocator.Allocate(1, 1);
    void* b = m_allocator.Allocate(8, 64);

    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, m_buffer + 64); // 1 バイトの後ろに 63 バイトの詰め物が入る
    EXPECT_EQ(m_allocator.Used(), 72u);
}

TEST_F(LinearAllocatorTest, ExactFitSucceedsAndOneMoreByteFails)
{
    EXPECT_NE(m_allocator.Allocate(1000, 1), nullptr);
    EXPECT_NE(m_allocator.Allocate(24, 1), nullptr); // ちょうど 1024 バイト
    EXPECT_EQ(m_allocator.Remaining(), 0u);
    EXPECT_EQ(m_allocator.Allocate(1, 1), nullptr);
}

TEST_F(LinearAllocatorTest, FailureDoesNotChangeState)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto used = m_allocator.Used();

    EXPECT_EQ(m_allocator.Allocate(2000), nullptr);
    EXPECT_EQ(m_allocator.Used(), used); // 失敗しても位置は進まない
    EXPECT_NE(m_allocator.Allocate(100), nullptr);
}

TEST_F(LinearAllocatorTest, HugeSizeDoesNotOverflow)
{
    ASSERT_NE(m_allocator.Allocate(1, 1), nullptr);
    // offset + size があふれて小さな値になると、誤って成功してしまう
    EXPECT_EQ(m_allocator.Allocate(std::numeric_limits<std::size_t>::max()), nullptr);
    EXPECT_EQ(m_allocator.Allocate(std::numeric_limits<std::size_t>::max() - 8, 16), nullptr);
}

TEST_F(LinearAllocatorTest, ResetReusesSameMemory)
{
    void* first = m_allocator.Allocate(100);
    ASSERT_NE(m_allocator.Allocate(200), nullptr);

    m_allocator.Reset();
    EXPECT_EQ(m_allocator.Used(), 0u);
    EXPECT_EQ(m_allocator.Allocate(100), first);
}

TEST_F(LinearAllocatorTest, RewindToMarker)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto marker = m_allocator.GetMarker();

    void* temp = m_allocator.Allocate(200);
    ASSERT_NE(temp, nullptr);
    ASSERT_NE(m_allocator.Allocate(300), nullptr);

    m_allocator.RewindTo(marker);
    EXPECT_EQ(m_allocator.Used(), marker);
    EXPECT_EQ(m_allocator.Allocate(200), temp); // マーカーの後ろから再利用される
}

TEST_F(LinearAllocatorTest, ScopeRewindsOnExit)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto before = m_allocator.Used();
    {
        gmem::LinearScope scope(m_allocator);
        ASSERT_NE(m_allocator.Allocate(500), nullptr);
        EXPECT_GT(m_allocator.Used(), before);
    }
    EXPECT_EQ(m_allocator.Used(), before);
}

TEST_F(LinearAllocatorTest, PeakUsedSurvivesReset)
{
    ASSERT_NE(m_allocator.Allocate(300, 1), nullptr);
    m_allocator.Reset();
    ASSERT_NE(m_allocator.Allocate(100, 1), nullptr);

    EXPECT_EQ(m_allocator.Used(), 100u);
    EXPECT_EQ(m_allocator.PeakUsed(), 300u);
}

TEST_F(LinearAllocatorTest, OwnsOnlyAllocatedRange)
{
    void* p = m_allocator.Allocate(64);
    EXPECT_TRUE(m_allocator.Owns(p));
    EXPECT_FALSE(m_allocator.Owns(m_buffer + 512)); // バッファの中でも、まだ確保していない場所
    m_allocator.Reset();
    EXPECT_FALSE(m_allocator.Owns(p)); // Reset の後は持ち主ではない
}

TEST_F(LinearAllocatorTest, MoveTransfersState)
{
    void* p = m_allocator.Allocate(64);
    gmem::LinearAllocator moved = std::move(m_allocator);

    EXPECT_TRUE(moved.Owns(p));
    EXPECT_EQ(moved.Used(), 64u);
    EXPECT_EQ(m_allocator.Capacity(), 0u); // ムーブ元は空になる
    EXPECT_EQ(m_allocator.Allocate(1), nullptr);
}

TEST_F(LinearAllocatorTest, DebugFillMarksAllocatedAndFreedMemory)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(16));
    EXPECT_EQ(p[0], gmem::kAllocatedFill);
    EXPECT_EQ(p[15], gmem::kAllocatedFill);

    m_allocator.Reset();
    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
    EXPECT_EQ(gmem::test::PeekFreed(p, 15), gmem::kFreedFill);
#endif
}

TEST_F(LinearAllocatorTest, DeallocateForeignPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;

    int local = 0;
    m_allocator.Deallocate(&local);
    EXPECT_EQ(catcher.Count(), 1);
}

TEST(LinearAllocatorDeathTest, RewindForwardAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator allocator(buffer, sizeof(buffer));

    const auto marker = allocator.GetMarker();
    ASSERT_NE(allocator.Allocate(100), nullptr);
    const auto later = allocator.GetMarker();
    allocator.RewindTo(marker);

    // 巻き戻した後に、それより先のマーカーへ「巻き戻す」のは誤り
    EXPECT_DEATH(allocator.RewindTo(later), "marker <= m_offset");
}

TEST_F(LinearAllocatorTest, WorksThroughIAllocator)
{
    gmem::AllocatorAdapter adapter(m_allocator, "Linear");
    gmem::IAllocator& allocator = adapter;

    void* p = allocator.Allocate(32);
    EXPECT_TRUE(allocator.Owns(p));
    allocator.Deallocate(p);
}

//------------------------------------------------------------------------------
// アリーナの領域を管理するリニアアロケータのテスト
//------------------------------------------------------------------------------

namespace {

class LinearRegionTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 16_MiB}).has_value());
    }

    gmem::MemoryArena m_arena;
};

} // namespace

TEST_F(LinearRegionTest, CommitsOnDemandAsItGrows)
{
    gmem::ArenaRegion* region = *m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::LinearAllocator allocator(*region);
    EXPECT_EQ(region->CommittedSize(), 0u);

    ASSERT_NE(allocator.Allocate(100), nullptr);
    EXPECT_EQ(region->CommittedSize(), 64_KiB);

    ASSERT_NE(allocator.Allocate(100_KiB), nullptr); // 先頭から約 100KB → 64KB 単位に切り上げて 128KB
    EXPECT_EQ(region->CommittedSize(), 128_KiB);
}

TEST_F(LinearRegionTest, ReturnsNullWhenBudgetIsExceeded)
{
    gmem::ArenaRegion* region =
        *m_arena.CreateRegion({.name = "Small", .size = 128_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    gmem::LinearAllocator allocator(*region);

    EXPECT_NE(allocator.Allocate(100_KiB), nullptr);
    EXPECT_EQ(allocator.Allocate(100_KiB), nullptr); // 領域の大きさが予算
}

TEST_F(LinearRegionTest, TrimCommittedReturnsUnusedPages)
{
    gmem::ArenaRegion* region = *m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::LinearAllocator allocator(*region);

    ASSERT_NE(allocator.Allocate(512_KiB), nullptr);
    EXPECT_EQ(region->CommittedSize(), 512_KiB);

    allocator.Reset();
    allocator.TrimCommitted();
    EXPECT_EQ(region->CommittedSize(), 0u);

    // デコミットした後も、また使える（必要な分がコミットし直される）
    void* p = allocator.Allocate(4_KiB);
    ASSERT_NE(p, nullptr);
    gmem::test::FillPattern(p, 4_KiB, 7);
    EXPECT_TRUE(gmem::test::CheckPattern(p, 4_KiB, 7));
}
