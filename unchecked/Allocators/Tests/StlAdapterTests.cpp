#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StlAdapters.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <list>
#include <map>
#include <memory_resource>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

using namespace gmem::literals;

static_assert(gmem::ReportsUsableSize<gmem::SizeClassAllocator>);
static_assert(!gmem::ReportsUsableSize<gmem::LinearAllocator>);

namespace {

class StlAdapterTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
        m_linearRegion = *m_arena.CreateRegion({.name = "Linear", .size = 4_MiB});
        m_small = *m_arena.CreateRegion({.name = "Small", .size = 8_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        m_large = *m_arena.CreateRegion({.name = "Large", .size = 8_MiB});
        m_linear = gmem::LinearAllocator(*m_linearRegion);
        m_sizeClass.emplace(*m_small, *m_large);
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_linearRegion = nullptr;
    gmem::ArenaRegion* m_small = nullptr;
    gmem::ArenaRegion* m_large = nullptr;
    gmem::LinearAllocator m_linear;
    std::optional<gmem::SizeClassAllocator> m_sizeClass;
};

} // namespace

//------------------------------------------------------------------------------
// std::pmr
//------------------------------------------------------------------------------

TEST_F(StlAdapterTest, PmrVectorUsesLinearAllocator)
{
    gmem::MemoryResourceAdapter resource(m_linear);
    std::pmr::vector<int> values(&resource);
    for (int i = 0; i < 1000; ++i)
    {
        values.push_back(i);
    }
    EXPECT_TRUE(m_linear.Owns(values.data())); // 要素はリニアアロケータのメモリにある
    EXPECT_GT(m_linear.Used(), 1000 * sizeof(int)); // 再確保のたびに古い配列は捨てられたまま（解放されない）
}

TEST_F(StlAdapterTest, PmrNestedContainersPropagateResource)
{
    // pmr のコンテナは、要素のコンテナにも同じ resource を渡す（uses-allocator 構築）
    gmem::MemoryResourceAdapter resource(*m_sizeClass);
    std::pmr::unordered_map<int, std::pmr::string> names(&resource);
    names.emplace(1, "a fairly long string that does not fit in the small string buffer");
    EXPECT_EQ(names.at(1).get_allocator().resource(), &resource);
    EXPECT_TRUE(m_sizeClass->Owns(names.at(1).data()));
}

TEST_F(StlAdapterTest, PmrThrowsBadAllocWhenExhausted)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    gmem::MemoryResourceAdapter resource(tiny);
    std::pmr::vector<std::byte> bytes(&resource);
    EXPECT_THROW(bytes.resize(1024), std::bad_alloc);
}

TEST_F(StlAdapterTest, PmrFallsBackToUpstream)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    // 自分が尽きたら、upstream（ここではサイズクラス）に頼む
    gmem::MemoryResourceAdapter upstream(*m_sizeClass);
    gmem::MemoryResourceAdapter resource(tiny, &upstream);
    std::pmr::vector<std::byte> bytes(&resource);
    bytes.resize(1024);
    EXPECT_TRUE(m_sizeClass->Owns(bytes.data()));
}

//------------------------------------------------------------------------------
// StlAllocator
//------------------------------------------------------------------------------

TEST_F(StlAdapterTest, VectorWithStlAllocator)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    std::vector<int, Alloc> values{Alloc(*m_sizeClass)};
    for (int i = 0; i < 100; ++i)
    {
        values.push_back(i);
    }
    EXPECT_TRUE(m_sizeClass->Owns(values.data()));
    EXPECT_EQ(values[42], 42);
}

TEST_F(StlAdapterTest, NodeContainersAllocateNodesThroughRebind)
{
    // std::map は、int ではなく内部のノードの型でアロケータを作り直す（rebind）
    using Alloc = gmem::StlAllocator<std::pair<const int, int>, gmem::SizeClassAllocator>;
    std::map<int, int, std::less<>, Alloc> map{Alloc(*m_sizeClass)};
    for (int i = 0; i < 100; ++i)
    {
        map.emplace(i, i * i);
    }
    std::size_t usedBlocks = 0;
    for (std::uint32_t i = 0; i < gmem::SizeClassAllocator::kClassCount; ++i)
    {
        usedBlocks += m_sizeClass->GetClassStats(i).usedBlocks;
    }
    EXPECT_GE(usedBlocks, 100u); // 100 個のノード（と番兵のノード）がサイズクラスから確保されている
    EXPECT_EQ(map.at(9), 81);
}

TEST_F(StlAdapterTest, AllocateAtLeastReportsClassSize)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    Alloc alloc(*m_sizeClass);

    // int 5 個（20 バイト）は 32 バイトのクラスに入るので、実際には 8 個分使える
    const auto result = std::allocator_traits<Alloc>::allocate_at_least(alloc, 5);
    EXPECT_EQ(result.count, 8u);
    alloc.deallocate(result.ptr, result.count);
}

TEST_F(StlAdapterTest, VectorReserveUsesAllocateAtLeast)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    std::vector<int, Alloc> values{Alloc(*m_sizeClass)};
    values.reserve(5);
    // MSVC の std::vector は C++23 で allocate_at_least を使うので、余った分も容量になる
    EXPECT_EQ(values.capacity(), 8u);
}

TEST_F(StlAdapterTest, AllocatorsCompareByUnderlyingAllocator)
{
    gmem::SizeClassAllocator& sizeClass = *m_sizeClass;
    gmem::StlAllocator<int, gmem::SizeClassAllocator> a(sizeClass);
    gmem::StlAllocator<double, gmem::SizeClassAllocator> b(sizeClass);
    EXPECT_TRUE(a == b);

    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator other(buffer, sizeof(buffer));
    gmem::StlAllocator<int, gmem::LinearAllocator> c(other);
    gmem::StlAllocator<int, gmem::LinearAllocator> d(m_linear);
    EXPECT_FALSE(c == d);
}

TEST_F(StlAdapterTest, StlAllocatorThrowsWhenExhausted)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    std::vector<int, gmem::StlAllocator<int, gmem::LinearAllocator>> values{
        gmem::StlAllocator<int, gmem::LinearAllocator>(tiny)};
    EXPECT_THROW(values.resize(1000), std::bad_alloc);
}
