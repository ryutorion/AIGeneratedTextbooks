#include "AllocatorConformance.h"
#include "MultiThreadStress.h"

#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <queue>
#include <thread>
#include <vector>

using namespace gmem::literals;
using gmem::ThreadCachedPool;

static_assert(gmem::Allocator<ThreadCachedPool>);
static_assert(gmem::OwningAllocator<ThreadCachedPool>);

namespace {

// バッファと倉庫の管理領域を持つ、テスト用の入れ物
struct PoolStorage
{
    PoolStorage(std::size_t bytes, std::size_t blockSize)
        : buffer(bytes + 64), metadata(ThreadCachedPool::MetadataSize(bytes / blockSize))
    {
        pool.emplace(gmem::AlignUp(buffer.data(), 64), bytes, blockSize, 16, metadata.data(), metadata.size());
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<ThreadCachedPool> pool;
};

struct ThreadCachedPoolEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 16;
    static constexpr std::size_t kCapacity = 1_MiB;

    ThreadCachedPoolEnv() : storage(kCapacity, 1024) {}

    ~ThreadCachedPoolEnv()
    {
        // テストが終わったら在庫を倉庫に戻す（次のテストが同じスレッドのスロットを使うので）
        storage.pool->FlushAllUnsafe();
    }

    ThreadCachedPool& Get()
    {
        return *storage.pool;
    }

    PoolStorage storage;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(ThreadCachedPool, AllocatorConformanceTest, ::testing::Types<ThreadCachedPoolEnv>);
} // namespace gmem::test

TEST(ThreadCachedPoolTest, RefillAndFlushInBatches)
{
    PoolStorage storage(64 * 1000, 64);
    ThreadCachedPool& pool = *storage.pool;

    // 最初の確保で、未使用のブロックから kBatchSize 個が手元に来る
    void* first = pool.AllocateBlock();
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(pool.DepotFreeCount(), 1000u - ThreadCachedPool::kBatchSize);

    // 手元の在庫が kCacheCapacity を超えると、kBatchSize 個が倉庫に戻る
    std::vector<void*> blocks{first};
    for (int i = 0; i < 99; ++i)
    {
        blocks.push_back(pool.AllocateBlock());
    }
    for (void* p : blocks)
    {
        pool.Deallocate(p);
    }
    pool.FlushThisThread();
    EXPECT_EQ(pool.DepotFreeCount(), 1000u); // 全部が倉庫に戻った
}

TEST(ThreadCachedPoolTest, ConcurrentStress)
{
    PoolStorage storage(8_MiB, 512);
    ThreadCachedPool& pool = *storage.pool;

    const auto result = gmem::test::RunMultiThreadStress(pool, {.maxSize = 512, .crossThreadPercent = 30});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);

    pool.FlushAllUnsafe(); // 終わったスレッドの在庫も倉庫に戻す
    EXPECT_EQ(pool.DepotFreeCount(), pool.BlockCount());
}

TEST(ThreadCachedPoolTest, ProducerConsumerKeepsBalance)
{
    // スレッド A が確保し続け、スレッド B が解放し続ける。
    // B の在庫があふれて倉庫に戻り、A がそれを取ってくるので、小さなプールでも尽きない
    PoolStorage storage(64 * 512, 64);
    ThreadCachedPool& pool = *storage.pool;

    std::mutex mutex;
    std::queue<void*> queue;
    std::atomic<bool> done{false};
    std::atomic<int> failures{0};
    constexpr int kItems = 200'000;

    std::thread producer([&] {
        for (int i = 0; i < kItems; ++i)
        {
            void* p = nullptr;
            while ((p = pool.AllocateBlock()) == nullptr)
            {
                failures.fetch_add(1);
                std::this_thread::yield(); // 消費者が返すのを待つ
            }
            std::lock_guard guard(mutex);
            queue.push(p);
        }
        pool.FlushThisThread();
        done.store(true);
    });
    std::thread consumer([&] {
        for (;;)
        {
            void* p = nullptr;
            {
                std::lock_guard guard(mutex);
                if (!queue.empty())
                {
                    p = queue.front();
                    queue.pop();
                }
            }
            if (p != nullptr)
            {
                pool.Deallocate(p);
            }
            else if (done.load())
            {
                break;
            }
        }
        pool.FlushThisThread();
    });
    producer.join();
    consumer.join();

    EXPECT_EQ(pool.DepotFreeCount(), pool.BlockCount());
}

TEST(ThreadCachedPoolTest, ThreadSlotsAreReused)
{
    // スロットは 64 個しかないが、スレッドが終わると返されるので、何百個のスレッドを順に作っても使える
    PoolStorage storage(64 * 1024, 64);
    ThreadCachedPool& pool = *storage.pool;
    for (int i = 0; i < 300; ++i)
    {
        std::thread([&] {
            void* p = pool.AllocateBlock();
            ASSERT_NE(p, nullptr);
            pool.Deallocate(p);
            pool.FlushThisThread();
        }).join();
    }
    EXPECT_EQ(pool.DepotFreeCount(), pool.BlockCount());
}
