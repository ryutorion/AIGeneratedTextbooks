#include "AllocatorConformance.h"
#include "MultiThreadStress.h"

#include "gmem/LockFreePool.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <atomic>
#include <barrier>
#include <cstdint>
#include <thread>
#include <vector>

using namespace gmem::literals;
using gmem::LockFreePool;

static_assert(gmem::Allocator<LockFreePool>);
static_assert(gmem::OwningAllocator<LockFreePool>);

//------------------------------------------------------------------------------
// 共通テスト（1つのスレッド）
//------------------------------------------------------------------------------

namespace {

struct LockFreePoolEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 64;
    static constexpr std::size_t kCapacity = 1_MiB;
    static constexpr std::size_t kBlockSize = 1024;

    LockFreePoolEnv()
        : buffer(kCapacity), metadata(LockFreePool::MetadataSize(kCapacity / kBlockSize)),
          pool(buffer.data(), buffer.size(), kBlockSize, kMaxAlignment, metadata.data(), metadata.size())
    {
    }

    LockFreePool& Get()
    {
        return pool;
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    LockFreePool pool;
};

// 容量いっぱいのブロックを数えるため、バッファの先頭のアライメントの詰め物が出ないように 64 バイト境界のバッファを使う
struct AlignedBuffer
{
    explicit AlignedBuffer(std::size_t size) : storage(size + 64) {}
    std::byte* data()
    {
        return gmem::AlignUp(storage.data(), 64);
    }
    std::vector<std::byte> storage;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(LockFreePool, AllocatorConformanceTest, ::testing::Types<LockFreePoolEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 固有のテスト
//------------------------------------------------------------------------------

TEST(LockFreePoolTest, AllBlocksCanBeAllocatedAndReturned)
{
    AlignedBuffer buffer(64 * 100);
    std::vector<std::byte> metadata(LockFreePool::MetadataSize(100));
    LockFreePool pool(buffer.data(), 64 * 100, 64, 16, metadata.data(), metadata.size());
    ASSERT_EQ(pool.BlockCount(), 100u);

    std::vector<void*> blocks;
    while (void* p = pool.AllocateBlock())
    {
        blocks.push_back(p);
    }
    EXPECT_EQ(blocks.size(), 100u);
    EXPECT_EQ(pool.CountFreeBlocksUnsafe(), 0u);

    for (void* p : blocks)
    {
        pool.Deallocate(p);
    }
    EXPECT_EQ(pool.CountFreeBlocksUnsafe(), 100u);
}

TEST(LockFreePoolTest, ConcurrentStress)
{
    AlignedBuffer buffer(8_MiB);
    std::vector<std::byte> metadata(LockFreePool::MetadataSize(8_MiB / 512));
    LockFreePool pool(buffer.data(), 8_MiB, 512, 16, metadata.data(), metadata.size());

    const auto result = gmem::test::RunMultiThreadStress(pool, {.maxSize = 512, .crossThreadPercent = 30});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
    EXPECT_EQ(pool.CountFreeBlocksUnsafe(), pool.BlockCount()); // 全部が空きに戻った
}

TEST(LockFreePoolTest, TinyPoolUnderHeavyContention)
{
    // ブロックが 4 個しかないプールを 8 スレッドで奪い合う。ABA 問題が起きやすい、最も厳しい条件。
    // 同じブロックが2つのスレッドに同時に渡されていないことを、ブロックに書いた持ち主で確かめる
    constexpr int kThreads = 8;
    constexpr int kIterations = 200'000;
    AlignedBuffer buffer(64 * 4);
    std::vector<std::byte> metadata(LockFreePool::MetadataSize(4));
    LockFreePool pool(buffer.data(), 64 * 4, 64, 16, metadata.data(), metadata.size());

    // ブロックの中身はデバッグ用の埋め尽くしで上書きされるので、持ち主は別の配列に記録する
    std::atomic<int> owners[4] = {};
    std::atomic<int> doubleOwnership{0};
    std::barrier start(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&, t] {
            start.arrive_and_wait();
            for (int i = 0; i < kIterations; ++i)
            {
                void* block = pool.AllocateBlock();
                if (block == nullptr)
                {
                    continue; // 全部使われていた
                }
                auto& owner = owners[(static_cast<std::byte*>(block) - buffer.data()) / 64];
                // 持ち主として自分の番号を書く。前の値が「持ち主なし」（0）でなければ、二重に渡されている
                if (owner.exchange(t + 1) != 0)
                {
                    doubleOwnership.fetch_add(1);
                }
                std::this_thread::yield();
                if (owner.exchange(0) != t + 1)
                {
                    doubleOwnership.fetch_add(1); // 使っている間に、他のスレッドに上書きされた
                }
                pool.Deallocate(block);
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(doubleOwnership.load(), 0);
    EXPECT_EQ(pool.CountFreeBlocksUnsafe(), 4u);
}

TEST(LockFreePoolLearningTest, Atomic128IsNotLockFreeInMsvc)
{
    // 128 ビットの値（ポインタ + カウンタ）を std::atomic にしても、MSVC ではロックフリーにならない。
    // そのため本書は、番号（32 ビット）+ タグ（32 ビット）を 64 ビットにまとめる方法を選んだ
    struct PointerAndTag
    {
        void* pointer;
        std::uint64_t tag;
    };
    EXPECT_FALSE(std::atomic<PointerAndTag>::is_always_lock_free);
    EXPECT_TRUE(std::atomic<std::uint64_t>::is_always_lock_free);
}
