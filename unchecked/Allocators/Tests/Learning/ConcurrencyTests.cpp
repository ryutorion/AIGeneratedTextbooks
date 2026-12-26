// 第17章の学習テスト：並行処理の基本的な性質と、SpinLock の動作を確かめる。

#include "gmem/SpinLock.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

//------------------------------------------------------------------------------
// 17.1 アトミック
//------------------------------------------------------------------------------

TEST(ConcurrencyTest, AtomicsUpTo64BitsAreLockFree)
{
    // x64 では 64 ビットまでのアトミックは、ロックなしの命令（lock 付きの命令）で実現される
    EXPECT_TRUE(std::atomic<std::uint32_t>::is_always_lock_free);
    EXPECT_TRUE(std::atomic<std::uint64_t>::is_always_lock_free);
    EXPECT_TRUE(std::atomic<void*>::is_always_lock_free);
}

TEST(ConcurrencyTest, ReleaseAcquireMessagePassing)
{
    // 書き手：データを書いてから、release でフラグを立てる
    // 読み手：acquire でフラグを読み、立っていればデータが見えることが保証される
    for (int round = 0; round < 1000; ++round)
    {
        int data = 0;
        std::atomic<bool> ready{false};

        std::thread writer([&] {
            data = 42;
            ready.store(true, std::memory_order_release);
        });
        std::thread reader([&] {
            while (!ready.load(std::memory_order_acquire))
            {
            }
            EXPECT_EQ(data, 42);
        });
        writer.join();
        reader.join();
    }
}

TEST(ConcurrencyTest, CompareExchangeLoop)
{
    // CAS のループで「最大値の更新」をアトミックに行う
    std::atomic<int> maximum{0};
    auto updateMax = [&](int value) {
        int current = maximum.load(std::memory_order_relaxed);
        while (value > current && !maximum.compare_exchange_weak(current, value, std::memory_order_relaxed))
        {
            // 失敗すると current に最新の値が入るので、比べ直す
        }
    };

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 10'000; ++i)
            {
                updateMax(t * 10'000 + i);
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(maximum.load(), 79'999);
}

//------------------------------------------------------------------------------
// 17.2 ABA 問題：単純なロックフリーのスタックが壊れる様子を、1つのスレッドで手順を再現して確かめる
//------------------------------------------------------------------------------

namespace {

struct Node
{
    Node* next;
};

} // namespace

TEST(ConcurrencyTest, AbaProblemCorruptsNaiveLockFreeStack)
{
    Node c{nullptr};
    Node b{&c};
    Node a{&b};
    std::atomic<Node*> head{&a}; // スタック：A → B → C

    // スレッド 1 が Pop を始める：先頭 A と、その次 B を読んだところで中断される
    Node* expected = head.load();
    Node* next = expected->next; // B

    // スレッド 2 が割り込む：A と B を Pop し、A を Push し直す（スタック：A → C）
    head.store(&b);
    head.store(&c);
    a.next = &c;
    head.store(&a);

    // スレッド 1 が再開する：先頭はまだ A なので CAS は成功してしまう
    const bool succeeded = head.compare_exchange_strong(expected, next);
    EXPECT_TRUE(succeeded);
    // 先頭が、すでに Pop された B になってしまった。C はスタックから失われた
    EXPECT_EQ(head.load(), &b);
}

//------------------------------------------------------------------------------
// SpinLock
//------------------------------------------------------------------------------

TEST(SpinLockTest, ProvidesMutualExclusion)
{
    gmem::SpinLock lock;
    std::uint64_t counter = 0; // アトミックではない。ロックで守る

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&] {
            for (int i = 0; i < 100'000; ++i)
            {
                std::lock_guard guard(lock);
                ++counter;
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(counter, 800'000u);
}

TEST(SpinLockTest, TryLock)
{
    gmem::SpinLock lock;
    EXPECT_TRUE(lock.try_lock());
    EXPECT_FALSE(lock.try_lock()); // すでに取られている
    lock.unlock();
    EXPECT_TRUE(lock.try_lock());
    lock.unlock();
}

TEST(CacheAlignedTest, OccupiesWholeCacheLine)
{
    static_assert(sizeof(gmem::CacheAligned<int>) == 64);
    static_assert(alignof(gmem::CacheAligned<int>) == 64);
    gmem::CacheAligned<int> counters[4];
    EXPECT_EQ(reinterpret_cast<std::byte*>(&counters[1]) - reinterpret_cast<std::byte*>(&counters[0]), 64);
}
