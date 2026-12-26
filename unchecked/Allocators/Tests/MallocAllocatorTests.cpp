#include "AllocatorConformance.h"

#include "gmem/MallocAllocator.h"

#include <gtest/gtest.h>

static_assert(gmem::Allocator<gmem::MallocAllocator>);

namespace {

// 共通テストのための MallocAllocator の環境
struct MallocEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 0; // 上限なし

    gmem::MallocAllocator& Get()
    {
        return allocator;
    }

    gmem::MallocAllocator allocator;
};

} // namespace

// 実体化は、テストを登録した名前空間の中で行う決まり
namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Malloc, AllocatorConformanceTest, ::testing::Types<MallocEnv>);
} // namespace gmem::test

TEST(MallocAllocatorTest, ZeroSizeReturnsNull)
{
    gmem::MallocAllocator allocator;
    EXPECT_EQ(allocator.Allocate(0), nullptr);
}
