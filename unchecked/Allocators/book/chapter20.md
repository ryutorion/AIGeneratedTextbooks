# 第20章 ロックフリープールアロケータ

[← 前章：アトミックリニアアロケータ](chapter19.md) ｜ [目次へ戻る](README.md) ｜ [次章：スレッドローカルキャッシュ付きアロケータ →](chapter21.md)

[第11章](chapter11.md)のプールアロケータを、ロックを使わずに複数のスレッドから使えるようにします。プールのフリーリストは「先頭から取り出し、先頭に戻す」スタックなので、**ロックフリーのスタック**として実装できます。ロックフリーのスタックは、1986 年に R. K. Treiber が発表したことから **Treiber スタック**と呼ばれ、ロックフリーのデータ構造の最も基本的な例です。

本章の中心は、[第17章](chapter17.md)で見た **ABA 問題**をどう防ぐかです。そして、ベンチマークでは、ロックフリーという言葉への期待を裏切る結果を目にすることになります。

## 20.1 Treiber スタックによるロックフリーなフリーリスト

### Pop と Push

Treiber スタックは、先頭へのポインタ1つを CAS で付け替えるだけのスタックです。

```cpp
// Pop：先頭を取り出す
Node* old = head.load();
while (old != nullptr && !head.compare_exchange_weak(old, old->next)) {}
return old;

// Push：先頭に置く
Node* old = head.load();
do
{
    node->next = old;
} while (!head.compare_exchange_weak(old, node));
```

CAS が失敗するのは、読んでから書くまでの間に他のスレッドが先頭を書き換えた場合です。そのときは最新の先頭で計算し直します。誰かの CAS は必ず成功するので、全体としては必ず進みます（ロックフリー）。

### ABA 問題

[第17章](chapter17.md)で確かめたとおり、このままでは Pop が ABA 問題で壊れます。スレッド 1 が先頭 A とその次 B を読んだ後、スレッド 2 が A と B を取り出して A だけを戻すと、スレッド 1 の CAS は「先頭がまだ A だ」と判断して成功し、すでに使われている B を先頭にしてしまいます。

## 20.2 タグ付きインデックスによる ABA 対策（64bit CAS）

### タグ

ABA 問題の古典的な対策は、先頭のポインタに**タグ**（カウンタ）を添えることです。先頭を書き換えるたびにタグを1つ増やします。A → B → A と先頭が戻っても、タグは違う値になっているので、CAS は失敗します。

問題は、ポインタ（64 ビット）とタグを合わせると 128 ビットになることです。x64 には 128 ビットの CAS 命令（`cmpxchg16b`）がありますが、C++ の `std::atomic` で 128 ビットの構造体を使うと、MSVC ではロックフリーになりません（学習テストの `Atomic128IsNotLockFreeInMsvc`）。`_InterlockedCompareExchange128` という MSVC 独自の関数を直接使う方法もありますが、移植性がなく、コードも複雑になります。

### ポインタの代わりに番号を使う

本書では、[第11章](chapter11.md)の `HandlePool` と同じく、ブロックを**ポインタではなく 32 ビットの番号**で表します。すると、番号（32 ビット）とタグ（32 ビット）を **64 ビットに詰めて**、普通の `std::atomic<std::uint64_t>` の CAS で扱えます。

```text
先頭（64 ビット）: [ タグ 32 ビット | ブロックの番号 32 ビット ]
```

Pop も Push も、先頭を書き換えるたびにタグを1つ増やします。ABA が起きるのは、読んでから CAS するまでの間に、ちょうど 2^32 回（約 43 億回）先頭が書き換えられた場合だけで、現実には起きません。

### つなぎをサイドテーブルに置く

[第11章](chapter11.md)のプールでは、次のブロックへのつなぎを、空きブロックの中に埋め込んでいました。ロックフリーのプールでは、これに問題があります。

Pop の途中で、スレッド 1 が先頭のブロック A の「次」を読もうとしている間に、スレッド 2 が A を取り出して、利用者がそこにデータを書き込むかもしれません。スレッド 1 の読み込みと利用者の書き込みは、アトミックではない同じメモリへの同時のアクセス、つまり**データ競合**であり、C++ では未定義動作です（スレッド 1 の CAS は結局失敗するので、読んだ値が使われることはないのですが、それでも規則の上では未定義動作です）。

そこで、つなぎをブロックの中ではなく、**別の配列（サイドテーブル）**に `std::atomic<std::uint32_t>` として置きました。ブロック1つあたり 4 バイトの追加のメモリが必要ですが、どのスレッドがいつ読んでも、データ競合にはなりません。

### 遅延初期化

第11章と同じく、まだ一度も使っていないブロックは、先頭から順に切り出します。切り出しの位置 `m_untouched` は、第19章と同じく `fetch_add` で進めます。スタックが空で、未使用のブロックも尽きていたら、他のスレッドが解放したかもしれないので、最後にもう一度だけスタックを見てから失敗します。

## 20.3 実装

**`Allocators/include/gmem/LockFreePool.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// LockFreePool
//   複数のスレッドから同時に確保・解放できる固定長のプール。ロックを使わず、CAS だけで動く。
//   - 空きブロックのリストは Treiber スタック（先頭を CAS で付け替える片方向リスト）
//   - ABA 問題を防ぐため、先頭は「ブロックの番号（32 ビット）＋ タグ（32 ビット）」を 64 ビットにまとめて持ち、
//     先頭を書き換えるたびにタグを増やす
//   - 次のブロックへのつなぎは、ブロックの中ではなく別の配列（サイドテーブル）に置く
//------------------------------------------------------------------------------

class LockFreePool
{
public:
    static constexpr std::uint32_t kNil = 0xFFFF'FFFF;

    // blockCount 個のブロックに必要なサイドテーブルの大きさ
    [[nodiscard]] static constexpr std::size_t MetadataSize(std::size_t blockCount) noexcept
    {
        return blockCount * sizeof(std::atomic<std::uint32_t>);
    }

    LockFreePool() noexcept = default;

    // buffer を blockSize のブロックに分けて使う。metadata は MetadataSize(ブロックの数) バイト以上
    LockFreePool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                 void* metadata, std::size_t metadataSize) noexcept;

    LockFreePool(const LockFreePool&) = delete;
    LockFreePool& operator=(const LockFreePool&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    [[nodiscard]] void* AllocateBlock() noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, static_cast<std::size_t>(m_blockCount) * m_blockSize);
    }

    [[nodiscard]] std::size_t BlockSize() const noexcept
    {
        return m_blockSize;
    }

    [[nodiscard]] std::uint32_t BlockCount() const noexcept
    {
        return m_blockCount;
    }

    // 空きブロックの数を数える。他のスレッドが使っていないときに呼ぶこと（テスト用）
    [[nodiscard]] std::uint32_t CountFreeBlocksUnsafe() const noexcept;

private:
    // 先頭：下位 32 ビットがブロックの番号、上位 32 ビットがタグ
    static constexpr std::uint64_t Pack(std::uint32_t index, std::uint32_t tag) noexcept
    {
        return (static_cast<std::uint64_t>(tag) << 32) | index;
    }
    static constexpr std::uint32_t IndexOf(std::uint64_t head) noexcept
    {
        return static_cast<std::uint32_t>(head);
    }
    static constexpr std::uint32_t TagOf(std::uint64_t head) noexcept
    {
        return static_cast<std::uint32_t>(head >> 32);
    }

    [[nodiscard]] std::byte* BlockAt(std::uint32_t index) const noexcept
    {
        return m_begin + static_cast<std::size_t>(index) * m_blockSize;
    }

    std::byte* m_begin = nullptr;
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    std::uint32_t m_blockCount = 0;
    std::atomic<std::uint32_t>* m_next = nullptr; // サイドテーブル：ブロックごとの「次の空きブロック」

    // 全スレッドが書き込む変数は、それぞれ別のキャッシュラインに置く
    alignas(kCacheLineSize) std::atomic<std::uint64_t> m_head{Pack(kNil, 0)};
    alignas(kCacheLineSize) std::atomic<std::uint32_t> m_untouched{0}; // まだ一度も使っていないブロックの先頭
};

} // namespace gmem
```


**`Allocators/src/LockFreePool.cpp`**（新規）

```cpp
#include "gmem/LockFreePool.h"

#include <immintrin.h>

#include <algorithm>
#include <memory>

namespace gmem {
namespace {

// CAS に失敗したら、少し待ってからやり直す（指数バックオフ）。
// 失敗した全スレッドがすぐにやり直すと、先頭のキャッシュラインの奪い合いがさらに激しくなる
class Backoff
{
public:
    void Wait() noexcept
    {
        for (std::uint32_t i = 0; i < m_spins; ++i)
        {
            _mm_pause();
        }
        m_spins = m_spins < 64 ? m_spins * 2 : 64;
    }

private:
    std::uint32_t m_spins = 1;
};

} // namespace

LockFreePool::LockFreePool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                           void* metadata, std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");
    m_blockAlignment = blockAlignment;
    m_blockSize = AlignUp(std::max<std::size_t>(blockSize, 1), blockAlignment);

    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t count = bufferSize > padding ? (bufferSize - padding) / m_blockSize : 0;
    const std::size_t limit = std::min<std::size_t>(count, metadataSize / sizeof(std::atomic<std::uint32_t>));
    GMEM_ASSERT(limit == count, "サイドテーブルが足りません");
    m_blockCount = static_cast<std::uint32_t>(std::min<std::size_t>(limit, kNil - 1));

    // サイドテーブルの atomic を作る（使うときではなく、ここで全部作っておく）
    m_next = static_cast<std::atomic<std::uint32_t>*>(metadata);
    for (std::uint32_t i = 0; i < m_blockCount; ++i)
    {
        std::construct_at(&m_next[i], kNil);
    }
}

void* LockFreePool::AllocateBlock() noexcept
{
    // 1. 空きブロックのスタックから Pop する
    Backoff backoff;
    std::uint64_t head = m_head.load(std::memory_order_acquire);
    while (IndexOf(head) != kNil)
    {
        const std::uint32_t index = IndexOf(head);
        // 次のブロックを読む。この間に他のスレッドが index を Pop・Push し直しても、
        // 先頭のタグが変わるので、下の CAS は失敗する（ABA を防ぐ）
        const std::uint32_t next = m_next[index].load(std::memory_order_relaxed);
        const std::uint64_t newHead = Pack(next, TagOf(head) + 1);
        if (m_head.compare_exchange_weak(head, newHead, std::memory_order_acquire, std::memory_order_acquire))
        {
            std::byte* block = BlockAt(index);
            DebugFill(block, m_blockSize, kAllocatedFill);
            return block;
        }
        // 失敗したら head に最新の先頭が入っているので、少し待ってからやり直す
        backoff.Wait();
    }

    // 2. スタックが空なら、まだ一度も使っていないブロックを切り出す
    const std::uint32_t untouched = m_untouched.fetch_add(1, std::memory_order_relaxed);
    if (untouched < m_blockCount)
    {
        std::byte* block = BlockAt(untouched);
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }
    m_untouched.store(m_blockCount, std::memory_order_relaxed); // 増えすぎないように止めておく

    // 3. 切り出す間に、他のスレッドが解放したかもしれないので、もう一度だけスタックを見る
    head = m_head.load(std::memory_order_acquire);
    while (IndexOf(head) != kNil)
    {
        const std::uint32_t index = IndexOf(head);
        const std::uint32_t next = m_next[index].load(std::memory_order_relaxed);
        if (m_head.compare_exchange_weak(head, Pack(next, TagOf(head) + 1), std::memory_order_acquire,
                                         std::memory_order_acquire))
        {
            std::byte* block = BlockAt(index);
            DebugFill(block, m_blockSize, kAllocatedFill);
            return block;
        }
    }
    return nullptr;
}

void LockFreePool::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr) && static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_begin) % m_blockSize == 0,
                "このプールのブロックの先頭ではありません");

    const auto index = static_cast<std::uint32_t>(static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_begin) /
                                                  m_blockSize);
    DebugFill(ptr, m_blockSize, kFreedFill);

    // スタックに Push する。release で、ブロックへの書き込み（埋め尽くしなど）を次に Pop するスレッドに見せる
    Backoff backoff;
    std::uint64_t head = m_head.load(std::memory_order_relaxed);
    for (;;)
    {
        m_next[index].store(IndexOf(head), std::memory_order_relaxed);
        if (m_head.compare_exchange_weak(head, Pack(index, TagOf(head) + 1), std::memory_order_release,
                                         std::memory_order_relaxed))
        {
            return;
        }
        backoff.Wait();
    }
}

std::uint32_t LockFreePool::CountFreeBlocksUnsafe() const noexcept
{
    std::uint32_t count = 0;
    for (std::uint32_t index = IndexOf(m_head.load()); index != kNil; index = m_next[index].load())
    {
        ++count;
    }
    const std::uint32_t untouched = std::min(m_untouched.load(), m_blockCount);
    return count + (m_blockCount - untouched);
}

} // namespace gmem
```


### メモリオーダー

| 操作 | メモリオーダー | 理由 |
|---|---|---|
| Push の CAS | `release` | 解放する前のブロックへの書き込み（利用者のデータ、埋め尽くし）が、次にそのブロックを Pop したスレッドから見えるようにする |
| Pop の読み込みと CAS | `acquire` | Push した側の書き込みを見る。また、Pop した後にブロックに書き込む処理が、CAS より前に移動しないようにする |
| サイドテーブルの読み書き | `relaxed` | 先頭の CAS の release / acquire が順番を保証する |

### バックオフ

最初の実装では、CAS に失敗したらすぐにやり直していました。20.6節のベンチマークで、8 スレッドで極端に遅くなる（1秒あたり 6.5M 回）ことが分かったので、CAS に失敗するたびに、`_mm_pause` で待つ時間を倍々に延ばす**指数バックオフ**を入れました（`Backoff` クラス）。[第17章](chapter17.md)の `SpinLock` と同じ考え方です。失敗した全スレッドがすぐにやり直すと、先頭のキャッシュラインの奪い合いがさらに激しくなり、誰の CAS も成功しにくくなるからです。

## 20.4 メモリオーダーの正当性を確かめる

ロックフリーのコードは、**テストに通っても正しいとは限りません**。問題が起きる実行の順番は、ごくまれにしか起きないからです。また、x64 の CPU は読み書きの順番をほとんど入れ替えないので、メモリオーダーを間違えていても、x64 では動いてしまうことがあります（ARM などでは壊れる）。

ロックフリーのコードの正しさを高めるには、次のような方法を組み合わせます。

- **不変条件を言葉で書く**：「先頭のタグは、先頭を書き換えるたびに必ず増える」「ブロックは、スタックにあるか、ちょうど1つのスレッドが持っているかのどちらか」
- **最も厳しい条件でストレステストをする**：ブロックの数を極端に少なくして、奪い合いを最大にする（`TinyPoolUnderHeavyContention`）
- **静的・動的な解析ツールを使う**：Clang の ThreadSanitizer はデータ競合を検出できますが、MSVC にはまだありません。Clang（clang-cl）でビルドして確かめる方法があります
- **形式的な検証**：CDSChecker や Relacy などのモデル検査のツールは、すべての実行の順番を試します

本書では、2つ目のストレステストで確かめています。

## 20.5 テスト

**`Tests/LockFreePoolTests.cpp`**（新規）

```cpp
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
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -44,12 +44,13 @@
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\Lock.h" />
+    <ClInclude Include="include\gmem\LockFreePool.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
@@ -71,12 +72,13 @@
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
+    <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -48,12 +48,13 @@
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
     <ClCompile Include="Learning\ConcurrencyTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
+    <ClCompile Include="LockFreePoolTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
```


`TinyPoolUnderHeavyContention` は、ブロックが **4 個しかない**プールを 8 スレッドで 20 万回ずつ奪い合うテストです。ブロックが少ないほど、同じブロックが短い間に Pop と Push を繰り返すので、ABA 問題が起きやすくなります。各スレッドは、取り出したブロックの「持ち主」を別の配列に書き、少し待ってから、まだ自分が持ち主のままかを確かめます。同じブロックが2つのスレッドに同時に渡されていれば、持ち主が上書きされて検出できます。

実際に、タグを増やさない（`TagOf(head) + 1` を `TagOf(head)` にする）ように書き換えて試したところ、このテストは 5 回中 5 回とも失敗し、毎回数万回の「二重に渡された」ブロックが検出されました。読者も試してみてください。

## 20.6 ベンチマーク

**`Benchmarks/LockFreePoolBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"

#include <benchmark/benchmark.h>

#include <cstdlib>
#include <vector>

using namespace gmem::literals;

namespace {

constexpr std::size_t kBlockSize = 64;
constexpr std::size_t kPoolBytes = 64_MiB;

struct LockFreePoolEnv
{
    LockFreePoolEnv()
        : buffer(kPoolBytes), metadata(gmem::LockFreePool::MetadataSize(kPoolBytes / kBlockSize)),
          pool(buffer.data(), buffer.size(), kBlockSize, 16, metadata.data(), metadata.size())
    {
    }

    gmem::LockFreePool& Get()
    {
        return pool;
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool pool;
};

template <class Lock>
struct LockedPoolEnv
{
    LockedPoolEnv() : buffer(kPoolBytes), pool(buffer.data(), buffer.size(), kBlockSize, 16) {}

    gmem::ThreadSafeAllocator<gmem::PoolAllocator, Lock>& Get()
    {
        return pool;
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::PoolAllocator, Lock> pool;
};

//------------------------------------------------------------------------------
// 固定長（64 バイト）のブロックを、複数のスレッドから 16 個確保して 16 個解放する
//------------------------------------------------------------------------------

template <class Env>
void BM_MultiThreadFixedSize(benchmark::State& state)
{
    static Env* s_env = nullptr;
    if (state.thread_index() == 0)
    {
        s_env = new Env();
    }
    constexpr int kBlocks = 16;
    void* blocks[kBlocks];

    for (auto _ : state)
    {
        auto& allocator = s_env->Get();
        for (void*& block : blocks)
        {
            block = allocator.Allocate(kBlockSize, 16);
        }
        benchmark::DoNotOptimize(blocks);
        for (void* block : blocks)
        {
            allocator.Deallocate(block);
        }
    }
    state.SetItemsProcessed(state.iterations() * kBlocks);

    if (state.thread_index() == 0)
    {
        delete s_env;
        s_env = nullptr;
    }
}

} // namespace

using gmem::bench::MallocEnv;

#define GMEM_FIXED_MT_BENCHMARK(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadFixedSize, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_FIXED_MT_BENCHMARK(MallocEnv);
GMEM_FIXED_MT_BENCHMARK(LockedPoolEnv<gmem::SrwLock>);
GMEM_FIXED_MT_BENCHMARK(LockedPoolEnv<gmem::SpinLockPolicy>);
GMEM_FIXED_MT_BENCHMARK(LockFreePoolEnv);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -47,12 +47,13 @@
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
+    <ClCompile Include="LockFreePoolBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
```


64 バイトの固定長のブロックを、複数のスレッドから 16 個確保して 16 個解放する、を繰り返します。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_MultiThreadFixedSize" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

全スレッドの合計の、1秒あたりの確保と解放の回数（M/s）です。

| 環境 | 1 スレッド | 2 スレッド | 4 スレッド | 8 スレッド |
|---|---|---|---|---|
| `malloc` | 27.0 | 81.4 | 76.2 | 160.2 |
| プール + `SrwLock` | 46.9 | 42.3 | 34.7 | 21.6 |
| プール + `SpinLock` | 46.5 | 25.6 | 19.5 | 14.1 |
| ロックフリープール（バックオフなし） | 66.1 | 13.7 | 8.0 | 6.5 |
| **ロックフリープール（バックオフあり）** | 65.6 | 68.3 | 70.3 | 65.4 |

### 結果の読み方

**1 スレッドでは最速。** ロックを取らず、CAS 1回で確保できるので、ロックで守ったプールより約 4 割速くなりました。

**バックオフなしでは、スレッドが増えると壊滅的に遅い。** 8 スレッドでは 6.5 M/s で、1 スレッドの 10 分の 1、ロックで守ったプールの 3 分の 1 以下でした。CAS に失敗したスレッドがすぐにやり直し、先頭のキャッシュラインを奪い合い続けるので、ほとんどの CAS が失敗に終わります。ロックなら、待っているスレッドは眠り、ロックを持っているスレッドが邪魔されずに作業できますが、ロックフリーのコードは全員が同時に挑戦し続けます。**ロックフリーは、競合が激しいとロックより遅くなることがある**のです。

**バックオフで安定するが、スケールはしない。** バックオフを入れると、8 スレッドでも 65 M/s を保ち、ロックで守ったプールの約 3 倍になりました。しかし、スレッドを増やしても速くはなりません。先頭が1つしかない限り、すべての確保と解放が1か所で直列になるからです。[第19章](chapter19.md)の `fetch_add` と同じ問題です。

**`malloc` はスレッドを増やすと速くなる。** 8 スレッドでは、`malloc` がロックフリープールの約 2.5 倍速くなりました。`malloc` の実装は、スレッドごとに管理の情報を分けているからです。

ここから分かるのは、**共有の資源を1つ持つ限り、どれだけ巧妙に同期してもスケールしない**ということです。スケールさせるには、[第18章](chapter18.md)のシャーディングや[第19章](chapter19.md)の `LocalBuffer` のように、スレッドごとに資源を分けて、共有の資源に触る回数そのものを減らす必要があります。次章では、この考え方でプールをスケールさせます。

## 20.7 使いどころ

ロックフリープールが向いているのは、次のような場面です。

- **競合が少ない場面**：確保と解放の頻度がそれほど高くなく、同時に使うスレッドが少ない。1 スレッドでの速さとロックを使わないことの利点が生きる
- **ロックを取れない場面**：割り込みのハンドラ、優先度の高いオーディオのスレッドなど、他のスレッドの処理を待てない場面。ロックフリーなら、他のスレッドが途中で止まっても、自分は必ず進める（優先度の逆転が起きない）
- **次章のスレッドローカルキャッシュの「共有の倉庫」**：手元にない分をまとめて受け渡す場所として使う

## まとめ

- プールのフリーリストを Treiber スタックにすると、CAS だけで確保と解放ができる
- ABA 問題は、先頭にタグを添え、書き換えるたびに増やすことで防ぐ。ブロックを 32 ビットの番号で表せば、番号とタグを 64 ビットにまとめて普通の CAS で扱える
- つなぎをブロックの中に置くと、Pop の途中の読み込みが利用者の書き込みとデータ競合になる。サイドテーブルにアトミックとして置く
- ブロックが 4 個しかないプールを 8 スレッドで奪い合う、最も厳しい条件でテストした
- バックオフなしのロックフリープールは、8 スレッドでロックより遅かった。バックオフで安定したが、先頭が1つしかない限りスケールしない
