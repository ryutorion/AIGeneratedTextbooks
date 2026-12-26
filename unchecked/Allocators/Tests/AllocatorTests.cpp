#include "gmem/Allocator.h"
#include "gmem/MemoryError.h"

#include <gtest/gtest.h>

#include <cstddef>

namespace {

//------------------------------------------------------------------------------
// concept の確認用の型
//------------------------------------------------------------------------------

// 最小限の Allocator（固定のバッファから1回だけ確保できる）
class OneShotAllocator
{
public:
    void* Allocate(std::size_t size, std::size_t alignment = gmem::kDefaultAlignment) noexcept
    {
        ++allocateCount;
        void* p = gmem::AlignUp(m_buffer, alignment);
        const auto offset = static_cast<std::size_t>(gmem::PtrDiff(p, m_buffer));
        if (m_used || offset + size > sizeof(m_buffer))
        {
            return nullptr;
        }
        m_used = true;
        return p;
    }

    void Deallocate(void* ptr) noexcept
    {
        ++deallocateCount;
        if (ptr != nullptr)
        {
            m_used = false;
        }
    }

    bool Owns(const void* ptr) const noexcept
    {
        return gmem::IsInRange(ptr, m_buffer, sizeof(m_buffer));
    }

    void Reset() noexcept
    {
        m_used = false;
    }

    int allocateCount = 0;
    int deallocateCount = 0;

private:
    alignas(64) std::byte m_buffer[256]{};
    bool m_used = false;
};

// Owns も Reset も持たない Allocator
struct MinimalAllocator
{
    void* Allocate(std::size_t, std::size_t) noexcept { return nullptr; }
    void Deallocate(void*) noexcept {}
};

// noexcept でない Allocate は契約違反
struct ThrowingAllocator
{
    void* Allocate(std::size_t, std::size_t) { return nullptr; }
    void Deallocate(void*) noexcept {}
};

// Deallocate がない
struct AllocateOnly
{
    void* Allocate(std::size_t, std::size_t) noexcept { return nullptr; }
};

} // namespace

static_assert(gmem::Allocator<OneShotAllocator>);
static_assert(gmem::OwningAllocator<OneShotAllocator>);
static_assert(gmem::ResettableAllocator<OneShotAllocator>);

static_assert(gmem::Allocator<MinimalAllocator>);
static_assert(!gmem::OwningAllocator<MinimalAllocator>);
static_assert(!gmem::ResettableAllocator<MinimalAllocator>);

static_assert(!gmem::Allocator<ThrowingAllocator>);
static_assert(!gmem::Allocator<AllocateOnly>);

static_assert(gmem::Allocator<gmem::AllocatorAdapter<OneShotAllocator>>);

//------------------------------------------------------------------------------
// AllocatorAdapter
//------------------------------------------------------------------------------

TEST(AllocatorAdapterTest, ForwardsCallsToWrappedAllocator)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");
    gmem::IAllocator& allocator = adapter;

    EXPECT_EQ(allocator.Name(), "OneShot");
    EXPECT_EQ(&adapter.Get(), &concrete);

    void* p = allocator.Allocate(64, 32);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, 32));
    EXPECT_TRUE(allocator.Owns(p));
    EXPECT_EQ(concrete.allocateCount, 1);

    allocator.Deallocate(p);
    EXPECT_EQ(concrete.deallocateCount, 1);
}

TEST(AllocatorAdapterTest, DefaultAlignmentIsSixteen)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    void* p = adapter.Allocate(8);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, gmem::kDefaultAlignment));
    adapter.Deallocate(p);
}

TEST(AllocatorAdapterTest, DeallocateNullIsNoOp)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    adapter.Deallocate(nullptr);
    EXPECT_EQ(concrete.deallocateCount, 0); // IAllocator が nullptr を止める
}

TEST(AllocatorAdapterTest, OwnsReturnsFalseWhenNotSupported)
{
    MinimalAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "Minimal");

    int local = 0;
    EXPECT_FALSE(adapter.Owns(&local));
}

TEST(AllocatorAdapterTest, ReturnsNullWhenExhausted)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    void* first = adapter.Allocate(16);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(adapter.Allocate(16), nullptr); // 失敗は nullptr で伝える
    adapter.Deallocate(first);
}

//------------------------------------------------------------------------------
// MemoryError
//------------------------------------------------------------------------------

static_assert(gmem::ToString(gmem::MemoryError::OutOfMemory) == "OutOfMemory");

TEST(MemoryErrorTest, ExpectedCarriesValueOrError)
{
    const gmem::MemoryResult<int> ok = 42;
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(*ok, 42);

    const gmem::MemoryResult<int> ng = std::unexpected(gmem::MemoryError::InvalidArgument);
    ASSERT_FALSE(ng.has_value());
    EXPECT_EQ(ng.error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(gmem::ToString(ng.error()), "InvalidArgument");
}
