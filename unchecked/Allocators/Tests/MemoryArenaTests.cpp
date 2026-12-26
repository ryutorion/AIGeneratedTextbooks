#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>
#include <format>
#include <string>
#include <vector>

using namespace gmem::literals;

namespace {

DWORD QueryState(const void* ptr)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(ptr, &info, sizeof(info));
    return info.State;
}

class MemoryArenaTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
    }

    gmem::MemoryArena m_arena;
};

} // namespace

TEST(MemoryArenaInitTest, InitializeAndShutdown)
{
    gmem::MemoryArena arena;
    EXPECT_FALSE(arena.IsInitialized());

    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    EXPECT_TRUE(arena.IsInitialized());
    EXPECT_EQ(arena.ReservedSize(), 1_MiB);
    EXPECT_EQ(arena.RemainingSize(), 1_MiB);

    // 2回目の Initialize はエラー
    EXPECT_EQ(arena.Initialize({.reserveSize = 1_MiB}).error(), gmem::MemoryError::InvalidArgument);

    arena.Shutdown();
    EXPECT_FALSE(arena.IsInitialized());
    EXPECT_TRUE(arena.Regions().empty());
}

TEST(MemoryArenaInitTest, CreateRegionBeforeInitializeFails)
{
    gmem::MemoryArena arena;
    auto region = arena.CreateRegion({.name = "Engine", .size = 4_KiB});
    ASSERT_FALSE(region.has_value());
    EXPECT_EQ(region.error(), gmem::MemoryError::InvalidArgument);
}

TEST_F(MemoryArenaTest, UpfrontRegionIsCommittedAndWritable)
{
    auto region = m_arena.CreateRegion({.name = "Engine", .size = 1_MiB});
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& engine = **region;

    EXPECT_EQ(engine.Name(), "Engine");
    EXPECT_EQ(engine.Size(), 1_MiB);
    EXPECT_EQ(engine.CommittedSize(), 1_MiB);
    EXPECT_TRUE(gmem::IsAligned(engine.Base(), gmem::GetPageSize()));

    // 領域全体に書き込める
    std::fill_n(engine.Base(), engine.Size(), std::byte{0x5A});
    EXPECT_EQ(engine.Base()[engine.Size() - 1], std::byte{0x5A});
}

TEST_F(MemoryArenaTest, SizeIsRoundedUpToPageSize)
{
    auto region = m_arena.CreateRegion({.name = "Small", .size = 100});
    ASSERT_TRUE(region.has_value());
    EXPECT_EQ((*region)->Size(), 4_KiB);
}

TEST_F(MemoryArenaTest, PrefaultedRegionIsCommitted)
{
    auto region = m_arena.CreateRegion({.name = "Frame", .size = 256_KiB, .prefault = true});
    ASSERT_TRUE(region.has_value());
    EXPECT_EQ((*region)->CommittedSize(), 256_KiB);
    EXPECT_EQ((*region)->Base()[0], std::byte{0});
}

TEST_F(MemoryArenaTest, RegionsAreSeparatedByGuardPages)
{
    auto first = m_arena.CreateRegion({.name = "First", .size = 64_KiB});
    auto second = m_arena.CreateRegion({.name = "Second", .size = 64_KiB});
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());

    std::byte* firstEnd = (*first)->Base() + (*first)->Size();
    EXPECT_EQ(QueryState(firstEnd), static_cast<DWORD>(MEM_RESERVE)); // ガードページは予約のまま
    EXPECT_EQ((*second)->Base(), firstEnd + gmem::GetPageSize());
}

TEST_F(MemoryArenaTest, GuardPageCatchesOverrun)
{
    auto region = m_arena.CreateRegion({.name = "Victim", .size = 4_KiB});
    ASSERT_TRUE(region.has_value());
    volatile std::byte* end = (*region)->Base() + (*region)->Size();

    // 領域の直後に書き込むと、その場でアクセス違反になる
    EXPECT_DEATH(*end = std::byte{1}, "");
}

TEST(MemoryArenaNoGuardTest, RegionsAreContiguousWithoutGuardPages)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB, .guardPages = false}).has_value());

    auto first = arena.CreateRegion({.name = "First", .size = 64_KiB});
    auto second = arena.CreateRegion({.name = "Second", .size = 64_KiB});
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ((*second)->Base(), (*first)->Base() + 64_KiB);
}

TEST_F(MemoryArenaTest, OnDemandRegionCommitsInChunks)
{
    auto region = m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& level = **region;

    EXPECT_EQ(level.CommittedSize(), 0u);
    EXPECT_EQ(QueryState(level.Base()), static_cast<DWORD>(MEM_RESERVE));

    // 1 バイト求めても、64KB 単位でコミットされる
    ASSERT_TRUE(level.EnsureCommitted(1).has_value());
    EXPECT_EQ(level.CommittedSize(), 64_KiB);
    EXPECT_EQ(QueryState(level.Base()), static_cast<DWORD>(MEM_COMMIT));

    ASSERT_TRUE(level.EnsureCommitted(100_KiB).has_value());
    EXPECT_EQ(level.CommittedSize(), 128_KiB);

    // コミット済みの範囲なら何もしない
    ASSERT_TRUE(level.EnsureCommitted(10_KiB).has_value());
    EXPECT_EQ(level.CommittedSize(), 128_KiB);
}

TEST_F(MemoryArenaTest, OnDemandCommitIsClampedToRegionSize)
{
    auto region = m_arena.CreateRegion({
        .name = "Odd",
        .size = 100_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    ASSERT_TRUE(region.has_value());

    ASSERT_TRUE((*region)->EnsureCommitted(90_KiB).has_value());
    EXPECT_EQ((*region)->CommittedSize(), 100_KiB); // 128KB ではなく領域の大きさで止まる
}

TEST_F(MemoryArenaTest, EnsureCommittedBeyondBudgetFails)
{
    auto region = m_arena.CreateRegion({
        .name = "Budget",
        .size = 64_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
    });
    ASSERT_TRUE(region.has_value());

    auto result = (*region)->EnsureCommitted(64_KiB + 1);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), gmem::MemoryError::LimitExceeded);
}

TEST_F(MemoryArenaTest, ShrinkDecommitsTail)
{
    auto region = m_arena.CreateRegion({
        .name = "Shrink",
        .size = 256_KiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
    });
    ASSERT_TRUE(region.has_value());
    gmem::ArenaRegion& shrink = **region;

    ASSERT_TRUE(shrink.EnsureCommitted(256_KiB).has_value());
    shrink.Shrink(5_KiB); // ページ単位に切り上げて 8KB を残す

    EXPECT_EQ(shrink.CommittedSize(), 8_KiB);
    EXPECT_EQ(QueryState(shrink.Base() + 4_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(shrink.Base() + 8_KiB), static_cast<DWORD>(MEM_RESERVE));

    shrink.Shrink(0);
    EXPECT_EQ(shrink.CommittedSize(), 0u);
}

TEST_F(MemoryArenaTest, RejectsInvalidRegionDesc)
{
    EXPECT_EQ(m_arena.CreateRegion({.name = "Zero", .size = 0}).error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(m_arena.CreateRegion({.name = "", .size = 4_KiB}).error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(m_arena
                  .CreateRegion({
                      .name = "BadGranularity",
                      .size = 64_KiB,
                      .commitPolicy = gmem::CommitPolicy::OnDemand,
                      .commitGranularity = 1000,
                  })
                  .error(),
              gmem::MemoryError::InvalidArgument);

    ASSERT_TRUE(m_arena.CreateRegion({.name = "Dup", .size = 4_KiB}).has_value());
    EXPECT_EQ(m_arena.CreateRegion({.name = "Dup", .size = 4_KiB}).error(), gmem::MemoryError::InvalidArgument);
}

TEST_F(MemoryArenaTest, FailsWhenAddressSpaceRunsOut)
{
    ASSERT_TRUE(m_arena.CreateRegion({.name = "Big", .size = 60_MiB}).has_value());

    auto tooBig = m_arena.CreateRegion({.name = "TooBig", .size = 8_MiB});
    ASSERT_FALSE(tooBig.has_value());
    EXPECT_EQ(tooBig.error(), gmem::MemoryError::OutOfAddressSpace);

    // 失敗しても、残りに収まる領域は作れる
    EXPECT_TRUE(m_arena.CreateRegion({.name = "Fits", .size = 1_MiB}).has_value());
}

TEST_F(MemoryArenaTest, FailsWhenTooManyRegions)
{
    std::vector<std::string> names; // 名前は string_view で持たれるので、アリーナより長く生かす
    names.reserve(gmem::MemoryArena::kMaxRegions + 1);
    for (std::size_t i = 0; i < gmem::MemoryArena::kMaxRegions; ++i)
    {
        names.push_back(std::format("Region{}", i));
        ASSERT_TRUE(m_arena.CreateRegion({.name = names.back(), .size = 4_KiB}).has_value());
    }

    auto overflow = m_arena.CreateRegion({.name = "Overflow", .size = 4_KiB});
    ASSERT_FALSE(overflow.has_value());
    EXPECT_EQ(overflow.error(), gmem::MemoryError::LimitExceeded);
    m_arena.Shutdown(); // names より先に領域を捨てる
}

TEST_F(MemoryArenaTest, FindRegionByNameAndPointer)
{
    auto engine = m_arena.CreateRegion({.name = "Engine", .size = 64_KiB});
    auto level = m_arena.CreateRegion({.name = "Level", .size = 64_KiB});
    ASSERT_TRUE(engine.has_value());
    ASSERT_TRUE(level.has_value());

    EXPECT_EQ(m_arena.FindRegion("Engine"), *engine);
    EXPECT_EQ(m_arena.FindRegion("Level"), *level);
    EXPECT_EQ(m_arena.FindRegion("Missing"), nullptr);

    EXPECT_EQ(m_arena.FindRegionContaining((*level)->Base() + 100), *level);
    int local = 0;
    EXPECT_EQ(m_arena.FindRegionContaining(&local), nullptr);
}

TEST_F(MemoryArenaTest, TotalCommittedSize)
{
    ASSERT_TRUE(m_arena.CreateRegion({.name = "A", .size = 64_KiB}).has_value());
    auto b = m_arena.CreateRegion({.name = "B", .size = 1_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    ASSERT_TRUE(b.has_value());
    ASSERT_TRUE((*b)->EnsureCommitted(1).has_value());

    EXPECT_EQ(m_arena.TotalCommittedSize(), 64_KiB + 64_KiB);
    EXPECT_EQ(m_arena.Regions().size(), 2u);
}
