# 第21章 スレッドローカルキャッシュ付きアロケータ

[← 前章：ロックフリープールアロケータ](chapter20.md) ｜ [目次へ戻る](README.md) ｜ [次章：ジョブシステムと連携するアロケータ →](chapter22.md)

第18章から第20章で、繰り返し同じ結論にたどり着きました。

- 1つのロックで守ると、スレッドを増やすほど遅くなる（第18章）
- 1つの変数への `fetch_add` は、ロックがなくても全スレッドを直列にする（第19章）
- 1つの先頭への CAS は、バックオフを入れてもスケールしない（第20章）

そして、うまくいったのは、**スレッドごとに資源を分けて、共有の資源に触る回数そのものを減らした**ときでした（第18章のシャーディング、第19章の `LocalBuffer`）。

本章では、この考え方をプールに適用します。各スレッドが**手元の在庫**（キャッシュ）を持ち、確保と解放のほとんどを手元だけで済ませます。共有の**倉庫**に触るのは、在庫が尽きたときと、あふれたときだけです。これが、tcmalloc、jemalloc、mimalloc といった現代の高速なアロケータの中心にある仕組みです。

## 21.1 スレッドごとのキャッシュ（マガジン方式）

### 手元の在庫

各スレッドは、空きブロックのポインタを最大 64 個まで入れられる配列（マガジン）を手元に持ちます。

```text
スレッド A の在庫: [p1][p2][p3] ... [p20]          ← 確保はここから取り、解放はここに戻す
スレッド B の在庫: [q1][q2] ... [q45]
                       ↑↓ まとめて 32 個ずつ
共有の倉庫:        [r1][r2][r3] ... [r900]        ← ロックで守る
```

- **確保**：在庫の最後のブロックを取り出す。在庫が空なら、倉庫から 32 個をまとめて取ってくる
- **解放**：在庫の最後に戻す。在庫が 64 個で満杯なら、32 個をまとめて倉庫に返す

在庫の出し入れは、スレッド自身しか触らない配列の操作なので、**ロックもアトミック操作も要りません**。倉庫に触るのは、多くても 32 回の確保・解放に1回程度です。倉庫はロックで守っても、ロックの回数が 32 分の 1 になるので、競合はほとんど起きません。

この「弾倉（マガジン）を手元に持ち、空になったら倉庫で詰め替える」という設計は、Bonwick と Adams が 2001 年に発表した、スラブアロケータのマガジン層に由来します。

### 在庫の大きさと受け渡しの数

在庫の最大数（64）と、倉庫とのやりとりの数（32）は、トレードオフです。

- 大きいほど、倉庫に触る回数が減り、速くなる
- 大きいほど、各スレッドの手元で眠るブロックが増え、メモリの効率が下がる。最悪で「スレッドの数 × 64 ブロック」が、他のスレッドから使えなくなる

受け渡しの数を最大数の半分にしているのは、**ヒステリシス**のためです。在庫が満杯になって 32 個を返した直後は、まだ 32 個残っています。もし全部（64 個）を返すと、次の確保ですぐに空になり、倉庫から取ってくることになります。半分を返せば、確保と解放のどちらが続いても、しばらくは倉庫に触らずに済みます。

## 21.2 中央プールとの受け渡し（バッチ化）

倉庫は、解放されたブロックのポインタを積んだ配列（スタック）と、まだ一度も使っていないブロックの切り出し位置からなります。在庫から倉庫への返却は、ポインタ 32 個を `memcpy` で積むだけ、倉庫から在庫への補充は、32 個を `memcpy` で取り出し、足りなければ未使用のブロックを切り出すだけです。

倉庫は [第18章](chapter18.md)の SRW ロックで守ります。第20章のロックフリーのスタックを使う方法もありますが、32 個をまとめて受け渡すので、ロックの回数はもともと少なく、ロックフリーにする利点は小さいのです。単純な方法で十分なところには、単純な方法を使います。

## 21.3 別スレッドからの解放（リモートフリー）の処理

### 本章の設計では問題にならない

ゲームでは、あるスレッドが確保したメモリを、別のスレッドが解放することがよくあります（**リモートフリー**）。たとえば、ワーカーのスレッドが作ったデータを、メインスレッドが使い終わって解放する場合です。

本章のプールでは、ブロックはどれも同じ大きさで、どのスレッドの在庫にあっても区別しません。スレッド B が、スレッド A の確保したブロックを解放すると、そのブロックは**B の在庫**に入ります。それで何の問題もありません。

### 偏りは倉庫が吸収する

問題になるのは、**生産者と消費者**のように偏った使い方です。スレッド A が確保だけを、スレッド B が解放だけを続けると、A の在庫はすぐに空になり、B の在庫はすぐに満杯になります。

本章の設計では、B の在庫があふれると 32 個が倉庫に返され、A の在庫が空になると倉庫から 32 個を取ってきます。ブロックは、**倉庫を経由して B から A に流れる**ので、偏りがあっても自然に釣り合います。テストの `ProducerConsumerKeepsBalance` で、ブロックが 512 個しかないプールで 20 万回の受け渡しを行っても、ブロックが尽きないことを確かめています。

### 大きさがばらばらなら

mimalloc のように、スレッドごとに**別々のヒープ**（ページの集まり）を持つ設計では、リモートフリーはもっと難しい問題になります。ブロックを持ち主のスレッドのヒープに返す必要がありますが、持ち主のヒープは持ち主しか触らない前提なので、直接は返せません。mimalloc は、ページごとに「他のスレッドから返されたブロック」のためのロックフリーのリストを用意し、持ち主のスレッドが後でまとめて回収する、という方法を取っています。本書のプールは、大きさが1つで、倉庫が共通なので、この複雑さを避けられています。

## 21.4 スレッド終了時のキャッシュ回収

### スレッドのスロット

在庫は、プールのオブジェクトの中に、スレッドの**スロット**の番号で引ける配列として持たせました（最大 64 スロット）。`thread_local` の変数に在庫そのものを持たせると、プールごとに別の在庫が必要なのに、`thread_local` はプールのインスタンスごとには作れないからです。

スロットは `detail::ThisThreadSlot()` で、スレッドごとに1つ割り当てます。

- 割り当ては、64 ビットの「使用中のスロット」のビットマップを CAS で書き換えて行う
- スレッドが終わると、`thread_local` のオブジェクト（`SlotHolder`）のデストラクタで、スロットを返す
- 返されたスロットは、後から作られたスレッドが使い回す
- 64 スロットが尽きたら、そのスレッドは在庫を持たず、毎回倉庫を使う（遅いが正しく動く）

スロットを使い回すと、前のスレッドの在庫に残っていたブロックを、次のスレッドがそのまま使うことになります。ブロックはどれも同じなので問題ありません。ただし、前のスレッドが在庫に書いた内容が、次のスレッドから正しく見える必要があります。そこで、スロットを返すときは `release`、受け取るときは `acquire` のメモリオーダーで、ビットマップを書き換えています。

### 在庫の回収

スレッドが終わっても、在庫のブロックは在庫に残ったままです（次にそのスロットを使うスレッドが使う）。メモリを倉庫に戻したいときは、次の関数を使います。

- `FlushThisThread()`：呼んだスレッドの在庫を倉庫に返す。ワーカーのスレッドが終わる前に呼ぶ
- `FlushAllUnsafe()`：全スロットの在庫を倉庫に返す。どのスレッドもプールを使っていないとき（ゲームの終了時、テストの終わりなど）だけ呼べる

## 21.5 実装

**`Allocators/include/gmem/ThreadCachedPool.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"
#include "gmem/Lock.h"
#include "gmem/SpinLock.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

namespace detail {

// スレッドに 0 〜 kMaxThreadSlots - 1 の番号（スロット）を割り当てる。
// スレッドが終わると番号は返され、後から作られたスレッドが使い回す。
// 番号が尽きていたら kNoThreadSlot を返す
inline constexpr std::uint32_t kMaxThreadSlots = 64;
inline constexpr std::uint32_t kNoThreadSlot = 0xFFFF'FFFF;
[[nodiscard]] std::uint32_t ThisThreadSlot() noexcept;

} // namespace detail

//------------------------------------------------------------------------------
// ThreadCachedPool
//   スレッドごとの手元の在庫（キャッシュ）を持つ、固定長のプール。
//   - 確保：手元の在庫から取り出す。在庫がなければ、共有の倉庫からまとめて kBatchSize 個を取ってくる
//   - 解放：手元の在庫に戻す。在庫があふれたら、共有の倉庫にまとめて kBatchSize 個を返す
//   ほとんどの確保と解放は手元だけで終わり、ロックもアトミック操作も使わない。
//   別のスレッドが確保したブロックも、解放したスレッドの在庫に入る（ブロックはどれも同じ大きさなので区別しない）。
//------------------------------------------------------------------------------

class ThreadCachedPool
{
public:
    static constexpr std::uint32_t kCacheCapacity = 64; // 手元の在庫の最大数
    static constexpr std::uint32_t kBatchSize = 32;     // 倉庫とまとめてやりとりする数

    // blockCount 個のブロックに必要な倉庫の管理領域の大きさ
    [[nodiscard]] static constexpr std::size_t MetadataSize(std::size_t blockCount) noexcept
    {
        return blockCount * sizeof(void*);
    }

    ThreadCachedPool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                     void* metadata, std::size_t metadataSize) noexcept;

    ThreadCachedPool(const ThreadCachedPool&) = delete;
    ThreadCachedPool& operator=(const ThreadCachedPool&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    [[nodiscard]] void* AllocateBlock() noexcept
    {
        const std::uint32_t slot = detail::ThisThreadSlot();
        if (slot == detail::kNoThreadSlot) [[unlikely]]
        {
            return AllocateFromDepot(); // スロットが尽きたスレッドは、毎回倉庫を使う
        }
        Cache& cache = m_caches[slot].value;
        if (cache.count == 0 && !Refill(cache)) [[unlikely]]
        {
            return nullptr;
        }
        void* block = cache.blocks[--cache.count];
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(Owns(ptr), "このプールのブロックではありません");
        DebugFill(ptr, m_blockSize, kFreedFill);

        const std::uint32_t slot = detail::ThisThreadSlot();
        if (slot == detail::kNoThreadSlot) [[unlikely]]
        {
            ReturnToDepot(&ptr, 1);
            return;
        }
        Cache& cache = m_caches[slot].value;
        if (cache.count == kCacheCapacity) [[unlikely]]
        {
            Flush(cache, kBatchSize); // 在庫があふれたら、半分を倉庫に返す
        }
        cache.blocks[cache.count++] = ptr;
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_blockCount * m_blockSize);
    }

    // 呼んだスレッドの在庫を、すべて倉庫に返す（スレッドが終わる前などに呼ぶ）
    void FlushThisThread() noexcept;

    // すべてのスレッドの在庫を倉庫に返す。どのスレッドもこのプールを使っていないときに呼ぶこと
    void FlushAllUnsafe() noexcept;

    // 倉庫にある空きブロックの数と、まだ一度も使っていないブロックの数の合計（在庫は含まない）
    [[nodiscard]] std::size_t DepotFreeCount() const noexcept;

    [[nodiscard]] std::size_t BlockCount() const noexcept
    {
        return m_blockCount;
    }

private:
    struct Cache
    {
        std::uint32_t count = 0;
        void* blocks[kCacheCapacity];
    };

    GMEM_NOINLINE bool Refill(Cache& cache) noexcept;
    GMEM_NOINLINE void Flush(Cache& cache, std::uint32_t count) noexcept;
    [[nodiscard]] void* AllocateFromDepot() noexcept;
    void ReturnToDepot(void* const* blocks, std::uint32_t count) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    std::size_t m_blockCount = 0;

    // 共有の倉庫：解放されたブロックのポインタを積んだスタックと、未使用のブロックの切り出し位置。
    // まとめて出し入れするので、ロックを取る回数は kBatchSize 回の確保・解放に1回程度
    alignas(kCacheLineSize) SrwLock m_depotLock;
    void** m_depot = nullptr;
    std::size_t m_depotCount = 0;
    std::size_t m_untouched = 0;

    // スレッドごとの在庫。スレッドどうしのフォールスシェアリングを防ぐため、キャッシュラインに分けて置く
    std::array<CacheAligned<Cache>, detail::kMaxThreadSlots> m_caches{};
};

} // namespace gmem
```


**`Allocators/src/ThreadCachedPool.cpp`**（新規）

```cpp
#include "gmem/ThreadCachedPool.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <mutex>

namespace gmem {

//------------------------------------------------------------------------------
// スレッドのスロット
//------------------------------------------------------------------------------

namespace detail {
namespace {

// 使用中のスロットをビットで表す（ビット i が 1 ならスロット i は使用中）
std::atomic<std::uint64_t> g_usedSlots{0};

std::uint32_t ClaimSlot() noexcept
{
    std::uint64_t used = g_usedSlots.load(std::memory_order_relaxed);
    for (;;)
    {
        const std::uint64_t freeBits = ~used;
        if (freeBits == 0)
        {
            return kNoThreadSlot;
        }
        const auto slot = static_cast<std::uint32_t>(std::countr_zero(freeBits));
        // acquire：前にこのスロットを使っていたスレッドが在庫に書いた内容を見る
        if (g_usedSlots.compare_exchange_weak(used, used | (std::uint64_t{1} << slot), std::memory_order_acquire,
                                              std::memory_order_relaxed))
        {
            return slot;
        }
    }
}

// スレッドが終わるときにデストラクタでスロットを返す
struct SlotHolder
{
    std::uint32_t slot = ClaimSlot();

    ~SlotHolder()
    {
        if (slot != kNoThreadSlot)
        {
            // release：このスレッドが在庫に書いた内容を、次にスロットを使うスレッドに見せる
            g_usedSlots.fetch_and(~(std::uint64_t{1} << slot), std::memory_order_release);
        }
    }
};

} // namespace

std::uint32_t ThisThreadSlot() noexcept
{
    thread_local SlotHolder holder;
    return holder.slot;
}

} // namespace detail

//------------------------------------------------------------------------------
// ThreadCachedPool
//------------------------------------------------------------------------------

ThreadCachedPool::ThreadCachedPool(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                                   std::size_t blockAlignment, void* metadata, std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");
    m_blockAlignment = std::max(blockAlignment, alignof(void*));
    m_blockSize = AlignUp(std::max(blockSize, sizeof(void*)), m_blockAlignment);

    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, m_blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t count = bufferSize > padding ? (bufferSize - padding) / m_blockSize : 0;
    m_blockCount = std::min(count, metadataSize / sizeof(void*));
    GMEM_ASSERT(m_blockCount == count, "倉庫の管理領域が足りません");
    m_depot = static_cast<void**>(metadata);
}

bool ThreadCachedPool::Refill(Cache& cache) noexcept
{
    std::lock_guard guard(m_depotLock);

    // 1. 倉庫のスタックから、まとめて取ってくる
    const auto fromDepot = static_cast<std::uint32_t>(std::min<std::size_t>(m_depotCount, kBatchSize));
    m_depotCount -= fromDepot;
    std::memcpy(cache.blocks, m_depot + m_depotCount, fromDepot * sizeof(void*));
    cache.count = fromDepot;

    // 2. 足りなければ、まだ一度も使っていないブロックを切り出す
    while (cache.count < kBatchSize && m_untouched < m_blockCount)
    {
        cache.blocks[cache.count++] = m_begin + m_untouched * m_blockSize;
        ++m_untouched;
    }
    return cache.count > 0;
}

void ThreadCachedPool::Flush(Cache& cache, std::uint32_t count) noexcept
{
    count = std::min(count, cache.count);
    cache.count -= count;
    ReturnToDepot(cache.blocks + cache.count, count);
}

void* ThreadCachedPool::AllocateFromDepot() noexcept
{
    std::lock_guard guard(m_depotLock);
    if (m_depotCount > 0)
    {
        return m_depot[--m_depotCount];
    }
    if (m_untouched < m_blockCount)
    {
        return m_begin + m_untouched++ * m_blockSize;
    }
    return nullptr;
}

void ThreadCachedPool::ReturnToDepot(void* const* blocks, std::uint32_t count) noexcept
{
    std::lock_guard guard(m_depotLock);
    GMEM_ASSERT(m_depotCount + count <= m_blockCount, "倉庫があふれました（二重解放の可能性があります）");
    std::memcpy(m_depot + m_depotCount, blocks, count * sizeof(void*));
    m_depotCount += count;
}

void ThreadCachedPool::FlushThisThread() noexcept
{
    const std::uint32_t slot = detail::ThisThreadSlot();
    if (slot != detail::kNoThreadSlot)
    {
        Flush(m_caches[slot].value, kCacheCapacity);
    }
}

void ThreadCachedPool::FlushAllUnsafe() noexcept
{
    for (auto& cache : m_caches)
    {
        Flush(cache.value, kCacheCapacity);
    }
}

std::size_t ThreadCachedPool::DepotFreeCount() const noexcept
{
    std::lock_guard guard(const_cast<SrwLock&>(m_depotLock));
    return m_depotCount + (m_blockCount - m_untouched);
}

} // namespace gmem
```


確保と解放の速い経路（在庫からの出し入れ）はヘッダの中のインライン関数にし、補充と返却の遅い経路は `GMEM_NOINLINE` を付けた別の関数にしています。これまでの章と同じ、定番の分け方です。

各スロットの在庫は `CacheAligned<Cache>` で、キャッシュラインの境界に置いています。在庫は1つのスレッドしか書き込みませんが、隣のスロットの在庫と同じキャッシュラインに乗っていると、[第17章](chapter17.md)のフォールスシェアリングが起きるからです。

## 21.6 テスト

**`Tests/ThreadCachedPoolTests.cpp`**（新規）

```cpp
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
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -54,12 +54,13 @@
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
+    <ClInclude Include="include\gmem\ThreadCachedPool.h" />
     <ClInclude Include="include\gmem\ThreadSafeAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
@@ -78,12 +79,13 @@
     <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
+    <ClCompile Include="src\ThreadCachedPool.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -56,12 +56,13 @@
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
+    <ClCompile Include="ThreadCachedPoolTests.cpp" />
     <ClCompile Include="ThreadSafeAllocatorTests.cpp" />
     <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
```


| テスト | 確かめること |
|---|---|
| `RefillAndFlushInBatches` | 最初の確保で 32 個が手元に来て、全部を解放して在庫を返すと、倉庫に全部が戻る |
| `ConcurrentStress` | 8 スレッドのストレステストで中身が壊れず、全スロットの在庫を回収すると全ブロックが倉庫に戻る |
| `ProducerConsumerKeepsBalance` | 確保だけのスレッドと解放だけのスレッドの組で、ブロックが倉庫を経由して流れ、尽きない |
| `ThreadSlotsAreReused` | 300 個のスレッドを順に作っても、スロットが使い回されて動く |

## 21.7 ベンチマーク

第20章で作った固定長のマルチスレッドのベンチマークを、共通ベンチマークのヘッダに移し、本章のプールでも使えるようにしました。

**`Benchmarks/AllocatorBenchmarks.h`**（変更）

```diff
@@ -388,12 +388,49 @@ void BM_MultiThreadAllocFree(benchmark::State& state)
     {
         delete s_env;
         s_env = nullptr;
     }
 }
 
+//------------------------------------------------------------------------------
+// 固定長（64 バイト）のブロックを、複数のスレッドから 16 個確保して 16 個解放する（第20章、第21章）
+//------------------------------------------------------------------------------
+
+template <class Env>
+void BM_MultiThreadFixedSize(benchmark::State& state)
+{
+    static Env* s_env = nullptr;
+    if (state.thread_index() == 0)
+    {
+        s_env = new Env();
+    }
+    constexpr int kBlocks = 16;
+    void* blocks[kBlocks];
+
+    for (auto _ : state)
+    {
+        auto& allocator = s_env->Get();
+        for (void*& block : blocks)
+        {
+            block = allocator.Allocate(64, 16);
+        }
+        benchmark::DoNotOptimize(blocks);
+        for (void* block : blocks)
+        {
+            allocator.Deallocate(block);
+        }
+    }
+    state.SetItemsProcessed(state.iterations() * kBlocks);
+
+    if (state.thread_index() == 0)
+    {
+        delete s_env;
+        s_env = nullptr;
+    }
+}
+
 } // namespace gmem::bench
 
 // 共通ベンチマークをまとめて登録する。
 // BENCHMARK_TEMPLATE は関数名をトークンとして連結するので、名前空間付きの名前を渡せない。
 // そこで using 宣言で関数名を持ち込んでから登録する。
 #define GMEM_ALLOCATOR_BENCHMARKS(Env)                                             \
```


**`Benchmarks/LockFreePoolBenchmarks.cpp`**（変更）

```diff
@@ -47,51 +47,15 @@ struct LockedPoolEnv
     }
 
     std::vector<std::byte> buffer;
     gmem::ThreadSafeAllocator<gmem::PoolAllocator, Lock> pool;
 };
 
-//------------------------------------------------------------------------------
-// 固定長（64 バイト）のブロックを、複数のスレッドから 16 個確保して 16 個解放する
-//------------------------------------------------------------------------------
-
-template <class Env>
-void BM_MultiThreadFixedSize(benchmark::State& state)
-{
-    static Env* s_env = nullptr;
-    if (state.thread_index() == 0)
-    {
-        s_env = new Env();
-    }
-    constexpr int kBlocks = 16;
-    void* blocks[kBlocks];
-
-    for (auto _ : state)
-    {
-        auto& allocator = s_env->Get();
-        for (void*& block : blocks)
-        {
-            block = allocator.Allocate(kBlockSize, 16);
-        }
-        benchmark::DoNotOptimize(blocks);
-        for (void* block : blocks)
-        {
-            allocator.Deallocate(block);
-        }
-    }
-    state.SetItemsProcessed(state.iterations() * kBlocks);
-
-    if (state.thread_index() == 0)
-    {
-        delete s_env;
-        s_env = nullptr;
-    }
-}
-
 } // namespace
 
+using gmem::bench::BM_MultiThreadFixedSize;
 using gmem::bench::MallocEnv;
 
 #define GMEM_FIXED_MT_BENCHMARK(Env) \
     BENCHMARK_TEMPLATE(BM_MultiThreadFixedSize, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()
 
 GMEM_FIXED_MT_BENCHMARK(MallocEnv);
```


**`Benchmarks/ThreadCachedPoolBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"

#include <benchmark/benchmark.h>

#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

struct ThreadCachedPoolEnv
{
    static constexpr std::size_t kBytes = 64_MiB;
    static constexpr std::size_t kBlockSize = 64;

    ThreadCachedPoolEnv() : buffer(kBytes), metadata(gmem::ThreadCachedPool::MetadataSize(kBytes / kBlockSize))
    {
        pool.emplace(buffer.data(), buffer.size(), kBlockSize, 16, metadata.data(), metadata.size());
    }

    gmem::ThreadCachedPool& Get()
    {
        return *pool;
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> pool;
};

} // namespace

using gmem::bench::BM_MultiThreadFixedSize;

BENCHMARK_TEMPLATE(BM_MultiThreadFixedSize, ThreadCachedPoolEnv)
    ->Threads(1)
    ->Threads(2)
    ->Threads(4)
    ->Threads(8)
    ->UseRealTime();
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -54,12 +54,13 @@
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="ThreadCachedPoolBenchmarks.cpp" />
     <ClCompile Include="ThreadSafeAllocatorBenchmarks.cpp" />
     <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_MultiThreadFixedSize" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

64 バイトの固定長のブロックの確保と解放（全スレッドの合計、M/s）です。第20章の結果と、同じ実行の中で並べました。

| 環境 | 1 スレッド | 2 スレッド | 4 スレッド | 8 スレッド |
|---|---|---|---|---|
| `malloc` | 28.4 | 66.3 | 74.4 | 150.9 |
| プール + `SrwLock` | 44.8 | 44.0 | 38.8 | 21.3 |
| ロックフリープール | 65.2 | 65.0 | 67.2 | 62.1 |
| **スレッドローカルキャッシュ** | **227.6** | **402.6** | **588.2** | **533.3** |

### 結果の読み方

**1 スレッドでも最速。** 在庫からの出し入れは、配列の添え字を1つ増減するだけなので、ロックフリープールの CAS よりも速く、1 スレッドで約 3.5 倍でした。

**スレッドを増やすと速くなる。** 4 スレッドで 588 M/s に達しました。ロックフリープールの約 9 倍、`malloc` の約 8 倍です。8 スレッドでは 4 スレッドより少し下がりましたが、それでも `malloc` の約 3.5 倍です。8 スレッドで伸びが止まるのは、8 個のスレッドが 8 個の P コアに 1 つずつではなく、同じ物理コアの 2 つのハイパースレッドに載ることがあるためと考えられます。

第18章から第21章を通して分かったことをまとめると、次のようになります。

| 方法 | 共有の資源に触る頻度 | 8 スレッドでのスケーリング |
|---|---|---|
| 1つのロック | 毎回 | 遅くなる |
| ロックフリー（1つの先頭） | 毎回 | 横ばい |
| シャーディング | 毎回（ただしスレッドごとに別の資源） | 速くなる |
| スレッドローカルキャッシュ | 32 回に1回程度 | 速くなる |

同期の**方法**（ロックか、アトミックか）よりも、同期の**回数**を減らすことのほうが、はるかに大きな効果があります。

## 21.8 使いどころ

| 場面 | 理由 |
|---|---|
| 多数のワーカーが、同じ型のオブジェクトを頻繁に作って消す | パーティクル、ジョブの記述子、メッセージ、イベントなど |
| スレッドをまたぐ受け渡しが多いデータ | リモートフリーが自然に扱える |
| [第15章](chapter15.md)のサイズクラスアロケータの、各クラスの前段 | クラスごとに在庫を持てば、汎用のスレッドセーフなアロケータになる（jemalloc や tcmalloc と同じ構成） |

注意点は、**在庫の分だけメモリが眠る**ことです。64 スロット × 64 ブロックの在庫が満杯になると、4096 ブロックが倉庫から見えなくなります。プールの容量は、この分を見込んで決める必要があります。

## まとめ

- 各スレッドが手元の在庫（マガジン）を持ち、確保と解放のほとんどを、ロックもアトミック操作もなしで済ませる
- 在庫が空になったら倉庫からまとめて取ってきて、あふれたらまとめて返す。返す数を最大数の半分にして、出し入れの繰り返しを防ぐ
- 別のスレッドが確保したブロックも、解放したスレッドの在庫に入れる。生産者と消費者の偏りは、倉庫を経由して釣り合う
- 在庫はプールの中に、スレッドのスロットの番号で引ける配列として持たせた。スロットはスレッドが終わると返され、使い回される
- 8 スレッドで `malloc` の約 3.5 倍、ロックフリープールの約 8.6 倍速かった。同期の方法よりも、同期の回数を減らすことが大切
