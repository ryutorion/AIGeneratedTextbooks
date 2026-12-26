// 第26章 デバッグ支援機能のテスト

#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/AsanSupport.h"
#include "gmem/DebugAllocator.h"
#include "gmem/GuardedPageAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>

using namespace gmem::literals;

namespace gmem::test {

//------------------------------------------------------------------------------
// DebugAllocator も、ほかのアロケータと同じ共通テストを通る
//------------------------------------------------------------------------------

struct DebugTlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 256;
    static constexpr std::size_t kCapacity = 1_MiB;

    DebugTlsfEnv() : buffer(kCapacity), allocator(buffer.data(), buffer.size()) {}

    DebugAllocator<TlsfAllocator>& Get()
    {
        return allocator;
    }

    std::vector<std::byte> buffer;
    DebugAllocator<TlsfAllocator> allocator;
};

using DebugAllocatorTypes = ::testing::Types<DebugTlsfEnv>;
INSTANTIATE_TYPED_TEST_SUITE_P(Debug, AllocatorConformanceTest, DebugAllocatorTypes);

} // namespace gmem::test

namespace {

using gmem::DebugAllocator;
using gmem::test::ScopedAssertCatcher;

class DebugAllocatorTest : public ::testing::Test
{
protected:
    std::vector<std::byte> m_buffer = std::vector<std::byte>(1_MiB);
    DebugAllocator<gmem::TlsfAllocator> m_allocator{m_buffer.data(), m_buffer.size()};
};

TEST_F(DebugAllocatorTest, ReturnsAlignedMemoryWithGuards)
{
    for (std::size_t alignment : {8u, 16u, 64u, 256u, 4096u})
    {
        void* p = m_allocator.Allocate(100, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        // 前後のガードは 0xFD
        auto* bytes = static_cast<std::byte*>(p);
        EXPECT_EQ(bytes[-1], DebugAllocator<gmem::TlsfAllocator>::kGuardFill);
        EXPECT_EQ(bytes[100], DebugAllocator<gmem::TlsfAllocator>::kGuardFill);
        // 確保した直後は 0xCD で埋まっている（構成によらない）
        EXPECT_EQ(bytes[0], gmem::kAllocatedFill);
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.LiveCount(), 0u);
    EXPECT_EQ(m_allocator.ErrorCount(), 0u);
}

TEST_F(DebugAllocatorTest, DetectsBufferOverrun)
{
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    p[32] = std::byte{0}; // 1 バイトはみ出して書き込む
    EXPECT_EQ(m_allocator.CheckAllGuards(), 1u);

    ScopedAssertCatcher catcher;
    m_allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.ErrorCount(), 1u);
#if GMEM_ENABLE_ASSERTS
    EXPECT_EQ(catcher.Count(), 1);
#endif
}

TEST_F(DebugAllocatorTest, DetectsBufferUnderrun)
{
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    p[-3] = std::byte{0}; // 手前にはみ出して書き込む
    ScopedAssertCatcher catcher;
    m_allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.ErrorCount(), 1u);
}

TEST(DebugAllocatorDoubleFreeTest, DetectsDoubleFree)
{
    // 内側のアロケータが解放したメモリを書き換えると印が消えるので、
    // 個別の解放で何もしないリニアアロケータで確かめる
    std::vector<std::byte> buffer(64_KiB);
    DebugAllocator<gmem::LinearAllocator> allocator(buffer.data(), buffer.size());
    void* p = allocator.Allocate(64);
    allocator.Deallocate(p);
    EXPECT_EQ(allocator.ErrorCount(), 0u);

    ScopedAssertCatcher catcher;
    allocator.Deallocate(p);
    EXPECT_EQ(allocator.ErrorCount(), 1u);
    EXPECT_EQ(allocator.LiveCount(), 0u); // 二重解放でリストが壊れていない
}

TEST_F(DebugAllocatorTest, ReportsLeaksWithSourceLocation)
{
    void* a = m_allocator.Allocate(10);
    const unsigned leakLine = __LINE__ + 1;
    void* leaked = m_allocator.Allocate(20);
    void* b = m_allocator.Allocate(30);
    m_allocator.Deallocate(a);
    m_allocator.Deallocate(b);

    // 生きているブロックは leaked だけ
    std::vector<gmem::DebugAllocationInfo> live;
    m_allocator.ForEachLive([&](const gmem::DebugAllocationInfo& info) { live.push_back(info); });
    ASSERT_EQ(live.size(), 1u);
    EXPECT_EQ(live[0].ptr, leaked);
    EXPECT_EQ(live[0].size, 20u);
    EXPECT_EQ(live[0].id, 2u);
    EXPECT_EQ(live[0].location.line(), leakLine);
    EXPECT_NE(std::string(live[0].location.file_name()).find("DebugAllocatorTests.cpp"), std::string::npos);

    // 報告の文字列に「ファイル名(行)」が含まれる（Visual Studio の出力ウィンドウでダブルクリックして飛べる形）
    std::FILE* file = nullptr;
    ASSERT_EQ(tmpfile_s(&file), 0);
    EXPECT_EQ(m_allocator.ReportLeaks(file), 1u);
    std::rewind(file);
    char text[512]{};
    const std::size_t length = std::fread(text, 1, sizeof(text) - 1, file);
    std::fclose(file);
    EXPECT_NE(std::string(text, length).find("DebugAllocatorTests.cpp(" + std::to_string(leakLine) + ")"),
              std::string::npos);

    m_allocator.Deallocate(leaked);
    EXPECT_EQ(m_allocator.LiveCount(), 0u);
}

TEST_F(DebugAllocatorTest, FreedMemoryIsFilled)
{
    // 解放したブロックは 0xDD で埋められる（内側のアロケータが管理情報を書く部分を除く）
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(256));
    gmem::test::FillPattern(p, 256, 1);
    m_allocator.Deallocate(p);
    EXPECT_EQ(p[128], gmem::kFreedFill);
}

TEST(MaybeDebugAllocatorTest, SelectedByBuildConfiguration)
{
    using Heap = gmem::MaybeDebugAllocator<gmem::TlsfAllocator>;
#if GMEM_ENABLE_DEBUG_ALLOCATOR
    static_assert(std::is_same_v<Heap, DebugAllocator<gmem::TlsfAllocator>>);
#else
    static_assert(std::is_same_v<Heap, gmem::TlsfAllocator>);
#endif
    // どちらの構成でも、同じ書き方で構築して使える
    std::vector<std::byte> buffer(64_KiB);
    Heap heap(buffer.data(), buffer.size());
    void* p = heap.Allocate(100);
    ASSERT_NE(p, nullptr);
    heap.Deallocate(p);
}

//------------------------------------------------------------------------------
// GuardedPageAllocator
//------------------------------------------------------------------------------

TEST(GuardedPageAllocatorTest, PlacesBlockAtEndOfPage)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    const std::size_t page = gmem::GetPageSize();
    for (std::size_t size : {1u, 16u, 100u, 4096u, 10000u})
    {
        auto* p = static_cast<std::byte*>(allocator.Allocate(size, 1));
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(allocator.Owns(p));
        // ブロックの末尾がページ境界（＝ガードページの先頭）にぴったり合う
        EXPECT_TRUE(gmem::IsAligned(p + size, page));
        gmem::test::FillPattern(p, size, 7);
        EXPECT_TRUE(gmem::test::CheckPattern(p, size, 7));
        allocator.Deallocate(p);
    }
    EXPECT_EQ(allocator.LiveCount(), 0u);
}

TEST(GuardedPageAllocatorTest, NeverReusesAddresses)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    void* a = allocator.Allocate(64);
    allocator.Deallocate(a);
    void* b = allocator.Allocate(64);
    EXPECT_NE(a, b);
    allocator.Deallocate(b);
    EXPECT_EQ(allocator.UsedAddressSpace(), 2 * 3 * gmem::GetPageSize());
}

TEST(GuardedPageAllocatorTest, ReturnsNullWhenAddressSpaceRunsOut)
{
    gmem::GuardedPageAllocator allocator(64_KiB); // 16 ページ：3 ページずつなら 5 回まで
    int count = 0;
    while (void* p = allocator.Allocate(64))
    {
        allocator.Deallocate(p);
        ++count;
    }
    EXPECT_EQ(count, 5);
}

// 以下はアサートではなく、OS のアクセス違反で止まる。すべての構成で確かめられる

TEST(GuardedPageAllocatorDeathTest, OverrunCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    p[63] = std::byte{1}; // 範囲内は問題ない
    EXPECT_DEATH(p[64] = std::byte{1}, "");
}

TEST(GuardedPageAllocatorDeathTest, UseAfterFreeCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    allocator.Deallocate(const_cast<std::byte*>(p));
    EXPECT_DEATH(static_cast<void>(p[0]), "");
}

TEST(GuardedPageAllocatorDeathTest, DoubleFreeCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    void* p = allocator.Allocate(64);
    allocator.Deallocate(p);
    EXPECT_DEATH(allocator.Deallocate(p), "");
}

//------------------------------------------------------------------------------
// AddressSanitizer との連携（ASan を有効にしたビルドでだけ確かめる）
//------------------------------------------------------------------------------

#if GMEM_ASAN_ENABLED

TEST(AsanDeathTest, LinearAllocatorPoisonsAfterReset)
{
    std::vector<std::byte> buffer(4_KiB);
    gmem::LinearAllocator allocator(buffer.data(), buffer.size());
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    p[0] = std::byte{1};
    allocator.Reset();
    EXPECT_DEATH(static_cast<void>(p[0]), "use-after-poison");
}

TEST(AsanDeathTest, PoolAllocatorPoisonsFreedBlock)
{
    std::vector<std::byte> buffer(4_KiB);
    gmem::PoolAllocator pool(buffer.data(), buffer.size(), 64);
    auto* p = static_cast<volatile std::byte*>(pool.AllocateBlock());
    pool.Deallocate(const_cast<std::byte*>(p));
    EXPECT_DEATH(static_cast<void>(p[32]), "use-after-poison");
}

#endif

} // namespace
