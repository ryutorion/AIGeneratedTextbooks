#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <gtest/gtest.h>

#include <Windows.h>

#include <limits>
#include <utility>

using namespace gmem::literals;

namespace {

DWORD QueryState(const void* ptr)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(ptr, &info, sizeof(info));
    return info.State;
}

} // namespace

TEST(VirtualMemoryTest, PageSizeAndGranularity)
{
    EXPECT_EQ(gmem::GetPageSize(), 4_KiB);
    EXPECT_EQ(gmem::GetAllocationGranularity(), 64_KiB);
}

TEST(VirtualMemoryTest, DefaultConstructedIsEmpty)
{
    gmem::VirtualMemory memory;
    EXPECT_FALSE(memory.IsReserved());
    EXPECT_EQ(memory.Base(), nullptr);
    EXPECT_EQ(memory.Size(), 0u);
}

TEST(VirtualMemoryTest, ReserveRoundsUpToGranularity)
{
    auto memory = gmem::VirtualMemory::Reserve(100_KiB);
    ASSERT_TRUE(memory.has_value());

    EXPECT_TRUE(memory->IsReserved());
    EXPECT_EQ(memory->Size(), 128_KiB);
    EXPECT_TRUE(gmem::IsAligned(memory->Base(), 64_KiB));
    EXPECT_EQ(QueryState(memory->Base()), static_cast<DWORD>(MEM_RESERVE));
}

TEST(VirtualMemoryTest, ReserveLargeAddressSpaceIsCheap)
{
    // 予約は物理メモリを使わないので、搭載メモリより大きくても成功する
    auto memory = gmem::VirtualMemory::Reserve(256_GiB);
    ASSERT_TRUE(memory.has_value());
    EXPECT_EQ(memory->Size(), 256_GiB);
}

TEST(VirtualMemoryTest, ReserveRejectsInvalidSize)
{
    auto zero = gmem::VirtualMemory::Reserve(0);
    ASSERT_FALSE(zero.has_value());
    EXPECT_EQ(zero.error(), gmem::MemoryError::InvalidArgument);

    auto huge = gmem::VirtualMemory::Reserve(std::numeric_limits<std::size_t>::max());
    ASSERT_FALSE(huge.has_value());
    EXPECT_EQ(huge.error(), gmem::MemoryError::OutOfAddressSpace);
}

TEST(VirtualMemoryTest, CommitAndDecommit)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());
    std::byte* base = memory->Base();

    ASSERT_TRUE(memory->Commit(64_KiB, 8_KiB).has_value());
    EXPECT_EQ(QueryState(base + 64_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(base + 68_KiB), static_cast<DWORD>(MEM_COMMIT));
    EXPECT_EQ(QueryState(base + 72_KiB), static_cast<DWORD>(MEM_RESERVE));

    // コミットしたメモリは読み書きできる
    base[64_KiB] = std::byte{0xAB};
    EXPECT_EQ(base[64_KiB], std::byte{0xAB});

    memory->Decommit(64_KiB, 8_KiB);
    EXPECT_EQ(QueryState(base + 64_KiB), static_cast<DWORD>(MEM_RESERVE));
}

TEST(VirtualMemoryTest, CommitTwiceIsAllowed)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());

    ASSERT_TRUE(memory->Commit(0, 16_KiB).has_value());
    EXPECT_TRUE(memory->Commit(0, 32_KiB).has_value()); // 一部がコミット済みでもよい
}

TEST(VirtualMemoryTest, CommitRejectsInvalidRange)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());

    EXPECT_EQ(memory->Commit(100, 4_KiB).error(), gmem::MemoryError::InvalidArgument);   // ページ境界でない
    EXPECT_EQ(memory->Commit(0, 100).error(), gmem::MemoryError::InvalidArgument);       // ページの倍数でない
    EXPECT_EQ(memory->Commit(0, 2_MiB).error(), gmem::MemoryError::InvalidArgument);     // 範囲外
    EXPECT_EQ(memory->Commit(1_MiB, 4_KiB).error(), gmem::MemoryError::InvalidArgument); // 範囲外

    gmem::VirtualMemory empty;
    EXPECT_EQ(empty.Commit(0, 4_KiB).error(), gmem::MemoryError::InvalidArgument);
}

TEST(VirtualMemoryTest, MoveTransfersOwnership)
{
    auto reserved = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(reserved.has_value());
    std::byte* base = reserved->Base();

    gmem::VirtualMemory moved = std::move(*reserved);
    EXPECT_FALSE(reserved->IsReserved()); // ムーブ元は空になる
    EXPECT_EQ(moved.Base(), base);
    EXPECT_EQ(moved.Size(), 1_MiB);

    gmem::VirtualMemory assigned;
    assigned = std::move(moved);
    EXPECT_FALSE(moved.IsReserved());
    EXPECT_EQ(assigned.Base(), base);
}

TEST(VirtualMemoryTest, ReleaseFreesAddressSpace)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    ASSERT_TRUE(memory.has_value());
    std::byte* base = memory->Base();

    memory->Release();
    EXPECT_FALSE(memory->IsReserved());
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}

TEST(VirtualMemoryTest, DestructorReleases)
{
    std::byte* base = nullptr;
    {
        auto memory = gmem::VirtualMemory::Reserve(1_MiB);
        ASSERT_TRUE(memory.has_value());
        base = memory->Base();
    }
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}
