#include "gmem/Alignment.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstddef>

using namespace gmem;
using namespace gmem::literals;

//------------------------------------------------------------------------------
// constexpr 関数はコンパイル時にも確かめる
//------------------------------------------------------------------------------

static_assert(!IsPowerOfTwo(0));
static_assert(IsPowerOfTwo(1));
static_assert(IsPowerOfTwo(64));
static_assert(!IsPowerOfTwo(96));

static_assert(AlignUp(0, 16) == 0);
static_assert(AlignUp(1, 16) == 16);
static_assert(AlignUp(16, 16) == 16);
static_assert(AlignUp(17, 16) == 32);
static_assert(AlignDown(31, 16) == 16);
static_assert(IsAligned(std::size_t{48}, 16));
static_assert(!IsAligned(std::size_t{40}, 16));

static_assert(4_KiB == 4096);
static_assert(2_MiB == 2 * 1024 * 1024);
static_assert(1_GiB == std::size_t{1} << 30);

static_assert(kDefaultAlignment == 16);
static_assert(kCacheLineSize == 64);

//------------------------------------------------------------------------------
// 実行時のテスト
//------------------------------------------------------------------------------

TEST(AlignmentTest, AlignUpWorksForAllPowersOfTwo)
{
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2)
    {
        for (std::size_t value = 0; value < 3 * alignment; ++value)
        {
            const std::size_t aligned = AlignUp(value, alignment);
            EXPECT_TRUE(IsAligned(aligned, alignment));
            EXPECT_GE(aligned, value);
            EXPECT_LT(aligned - value, alignment);
        }
    }
}

TEST(AlignmentTest, AlignDownWorksForAllPowersOfTwo)
{
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2)
    {
        for (std::size_t value = 0; value < 3 * alignment; ++value)
        {
            const std::size_t aligned = AlignDown(value, alignment);
            EXPECT_TRUE(IsAligned(aligned, alignment));
            EXPECT_LE(aligned, value);
            EXPECT_LT(value - aligned, alignment);
        }
    }
}

TEST(AlignmentTest, PointerAlignUp)
{
    alignas(64) std::byte buffer[256];

    for (std::size_t offset = 0; offset < 64; ++offset)
    {
        std::byte* p = buffer + offset;
        std::byte* aligned = AlignUp(p, 32);

        EXPECT_TRUE(IsAligned(aligned, 32));
        EXPECT_EQ(static_cast<std::size_t>(aligned - p), AlignmentPadding(p, 32));
        EXPECT_LT(AlignmentPadding(p, 32), 32u);
    }
}

TEST(AlignmentTest, AlreadyAlignedPointerIsUnchanged)
{
    alignas(64) std::byte buffer[64];
    EXPECT_EQ(AlignUp(buffer, 64), buffer);
    EXPECT_EQ(AlignmentPadding(buffer, 64), 0u);

    void* voidPtr = buffer;
    EXPECT_EQ(AlignUp(voidPtr, 16), voidPtr);
}

TEST(AlignmentTest, PtrAddAndPtrDiff)
{
    std::byte buffer[100];
    std::byte* p = PtrAdd(buffer, 40);

    EXPECT_EQ(p, buffer + 40);
    EXPECT_EQ(PtrDiff(p, buffer), 40);
    EXPECT_EQ(PtrDiff(buffer, p), -40);
}

TEST(AlignmentTest, IsInRange)
{
    std::byte buffer[100];

    EXPECT_TRUE(IsInRange(buffer, buffer, 100));
    EXPECT_TRUE(IsInRange(buffer + 99, buffer, 100));
    EXPECT_FALSE(IsInRange(buffer + 100, buffer, 100)); // 終端は範囲外
    EXPECT_FALSE(IsInRange(buffer - 1, buffer, 100));
    EXPECT_FALSE(IsInRange(buffer, buffer, 0));
}
