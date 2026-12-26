# 第18章 ロックによるスレッドセーフ化

[← 前章：並行処理の基礎](chapter17.md) ｜ [目次へ戻る](README.md) ｜ [次章：アトミックリニアアロケータ →](chapter19.md)

第2部で作ったアロケータは、どれもスレッドセーフではありません。複数のスレッドから同時に使うための最も簡単な方法は、**ロックで包む**ことです。本章では、どんなアロケータでもロックで包めるテンプレート `ThreadSafeAllocator` を作り、ロックの種類による違いと、ロックの**粒度**による違いを測ります。

## 18.1 ポリシーベース設計：`ThreadSafeAllocator<Allocator, LockPolicy>`

### ロックの方針をテンプレート引数で選ぶ

アロケータをロックで包む処理は、どのアロケータでも同じです。違うのは「どのロックを使うか」だけです。そこで、包むアロケータとロックの種類を、両方ともテンプレート引数で受け取ることにします。

```cpp
gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock> heap(*region);
```

このように、クラスの振る舞いの一部（ここではロックの方法）を、テンプレート引数で差し替えられる部品として切り出す設計を、**ポリシーベース設計**と呼びます。Andrei Alexandrescu の『Modern C++ Design』で広く知られるようになった手法です。仮想関数と違って、ポリシーの呼び出しはインライン展開されるので、実行時のコストがかかりません。

### ロックの方針

**`Allocators/include/gmem/Lock.h`**（新規）

```cpp
#pragma once

#include "gmem/SpinLock.h"

#include <mutex>

namespace gmem {

//------------------------------------------------------------------------------
// ThreadSafeAllocator に渡すロックの方針（ポリシー）。
// どれも lock() / unlock() を持つ（std::lock_guard で使える）。
//------------------------------------------------------------------------------

// 何もしないロック。1つのスレッドからしか使わないと分かっているとき、または比較用
struct NullLock
{
    void lock() noexcept {}
    void unlock() noexcept {}
};

// 標準のミューテックス
using MutexLock = std::mutex;

// Windows の SRW ロック。<Windows.h> をヘッダに持ち込まないように、操作は .cpp で行う
class SrwLock
{
public:
    SrwLock() noexcept = default;
    SrwLock(const SrwLock&) = delete;
    SrwLock& operator=(const SrwLock&) = delete;

    void lock() noexcept;
    void unlock() noexcept;
    [[nodiscard]] bool try_lock() noexcept;

private:
    void* m_lock = nullptr; // SRWLOCK はポインタ1つ分の大きさで、0 で初期化すればよい（SRWLOCK_INIT）
};

// 第17章のスピンロック
using SpinLockPolicy = SpinLock;

} // namespace gmem
```


**`Allocators/src/Lock.cpp`**（新規）

```cpp
#include "gmem/Lock.h"

#include <Windows.h>

namespace gmem {

static_assert(sizeof(SRWLOCK) == sizeof(void*), "SRWLOCK はポインタ1つ分の大きさのはず");

void SrwLock::lock() noexcept
{
    ::AcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock));
}

void SrwLock::unlock() noexcept
{
    ::ReleaseSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock));
}

bool SrwLock::try_lock() noexcept
{
    return ::TryAcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock)) != FALSE;
}

} // namespace gmem
```


4つのロックを用意しました。どれも `lock()` と `unlock()` を持つので、`std::lock_guard` でそのまま使えます。

| ロック | 用途 |
|---|---|
| `NullLock` | 何もしない。1つのスレッドからしか使わない場面や、ロックそのもののコストを測る比較用 |
| `MutexLock` | `std::mutex` |
| `SrwLock` | Windows の SRW ロック。[第17章](chapter17.md)で最も競合に強かった |
| `SpinLockPolicy` | 第17章の `SpinLock` |

`SrwLock` は、Windows の `SRWLOCK` を使いますが、ヘッダで `<Windows.h>` を読み込むと、`min` / `max` などのマクロや大量の宣言が利用者のコードに持ち込まれてしまいます。そこで、`SRWLOCK` の実体はポインタ1つ分の大きさで 0 で初期化すればよい、という仕様を利用して、ヘッダでは `void*` として持ち、操作は `.cpp` の中で行うようにしました。`static_assert` で大きさが一致することを確かめています。

## 18.2 実装

**`Allocators/include/gmem/ThreadSafeAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Allocator.h"
#include "gmem/Lock.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ThreadSafeAllocator<A, Lock>
//   どんなアロケータでも、ロックで包んで複数のスレッドから使えるようにする（ポリシーベース設計）。
//   ロックの種類はテンプレート引数で選ぶ：NullLock / MutexLock / SrwLock / SpinLockPolicy
//------------------------------------------------------------------------------

template <Allocator A, class Lock = SrwLock>
class ThreadSafeAllocator
{
public:
    // 包むアロケータを、引数をそのまま渡してこの中で作る（ムーブできないアロケータも包める）
    template <class... Args>
    explicit ThreadSafeAllocator(Args&&... args) : m_allocator(std::forward<Args>(args)...)
    {
    }

    ThreadSafeAllocator(const ThreadSafeAllocator&) = delete;
    ThreadSafeAllocator& operator=(const ThreadSafeAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        std::lock_guard guard(m_lock);
        return m_allocator.Allocate(size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return; // ロックを取る必要もない
        }
        std::lock_guard guard(m_lock);
        m_allocator.Deallocate(ptr);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        std::lock_guard guard(m_lock);
        return m_allocator.Owns(ptr);
    }

    void Reset() noexcept
        requires ResettableAllocator<A>
    {
        std::lock_guard guard(m_lock);
        m_allocator.Reset();
    }

    // ロックを取ったまま、中のアロケータに対して function を実行する（統計の取得など）
    template <class Function>
    decltype(auto) WithLock(Function&& function)
    {
        std::lock_guard guard(m_lock);
        return std::forward<Function>(function)(m_allocator);
    }

    // ロックを取らずに中のアロケータに触る。他のスレッドが使っていないと分かっているときだけ使う
    [[nodiscard]] A& UnsafeGet() noexcept
    {
        return m_allocator;
    }

private:
    A m_allocator;
    // ロックは、アロケータの状態と別のキャッシュラインに置く。
    // 待っているスレッドがロックを読み続けても、ロックを持っているスレッドの作業を邪魔しない
    alignas(kCacheLineSize) mutable Lock m_lock;
};

//------------------------------------------------------------------------------
// ShardedAllocator<A, Lock, N>
//   アロケータを N 個に分け（シャード）、スレッドごとに違うシャードから確保する。
//   ロックが N 個に分かれるので、競合が減る（ロックの粒度を細かくする）。
//   解放は、ポインタを持っているシャードを Owns で探してから行う（別のスレッドが確保したものも解放できる）。
//   Owns はロックを取らずに呼ぶので、A::Owns は「作った後に変わらないデータ」（管理するアドレスの範囲など）
//   だけを読むこと。TlsfAllocator や FreeListAllocator はこの条件を満たす。
//------------------------------------------------------------------------------

template <OwningAllocator A, class Lock, std::size_t N>
class ShardedAllocator
{
public:
    // シャード i を作るために、factory(i) で中のアロケータを作る
    template <class Factory>
    explicit ShardedAllocator(Factory&& factory)
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            m_shards[i].Emplace(factory(i));
        }
    }

    ShardedAllocator(const ShardedAllocator&) = delete;
    ShardedAllocator& operator=(const ShardedAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        // 自分のシャードが尽きていたら、他のシャードからも試す
        const std::size_t home = ThreadShardIndex();
        for (std::size_t i = 0; i < N; ++i)
        {
            Shard& shard = m_shards[(home + i) % N];
            std::lock_guard guard(shard.lock);
            if (void* ptr = shard.Get().Allocate(size, alignment))
            {
                return ptr;
            }
        }
        return nullptr;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        // 持ち主のシャードを、ロックを取らずにアドレスの範囲で探し、そのシャードのロックだけを取る。
        // 自分のシャードから探す：ほとんどの解放は、確保したスレッド自身が行うので、
        // 他のシャード（他のスレッドが書き込んでいるキャッシュライン）を読まずに済む
        const std::size_t home = ThreadShardIndex();
        for (std::size_t i = 0; i < N; ++i)
        {
            Shard& shard = m_shards[(home + i) % N];
            if (shard.Get().Owns(ptr))
            {
                std::lock_guard guard(shard.lock);
                shard.Get().Deallocate(ptr);
                return;
            }
        }
        GMEM_ASSERT(false, "どのシャードのメモリでもありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        for (const Shard& shard : m_shards)
        {
            if (shard.Get().Owns(ptr))
            {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] A& UnsafeShard(std::size_t index) noexcept
    {
        return m_shards[index].Get();
    }

private:
    // シャードごとに、ロックとアロケータを1つのキャッシュラインの境界から置く
    struct alignas(kCacheLineSize) Shard
    {
        template <class T>
        void Emplace(T&& allocator)
        {
            ::new (static_cast<void*>(storage)) A(std::forward<T>(allocator));
            constructed = true;
        }

        ~Shard()
        {
            if (constructed)
            {
                Get().~A();
            }
        }

        A& Get() noexcept
        {
            return *std::launder(reinterpret_cast<A*>(storage));
        }

        const A& Get() const noexcept
        {
            return *std::launder(reinterpret_cast<const A*>(storage));
        }

        mutable Lock lock;
        alignas(A) std::byte storage[sizeof(A)];
        bool constructed = false;
    };

    // スレッドごとに、最初に呼ばれた順に番号を振る
    static std::size_t ThreadShardIndex() noexcept
    {
        static std::atomic<std::size_t> s_next{0};
        thread_local const std::size_t t_index = s_next.fetch_add(1, std::memory_order_relaxed);
        return t_index % N;
    }

    std::array<Shard, N> m_shards;
};

} // namespace gmem
```


### `ThreadSafeAllocator`

**中で作る。** コンストラクタは可変長引数を受け取り、包むアロケータに完全転送して、メンバとして中で作ります。こうすると、[第15章](chapter15.md)の `SizeClassAllocator` のようにムーブできないアロケータも包めます。

```cpp
gmem::ThreadSafeAllocator<gmem::SizeClassAllocator> heap(*smallRegion, *largeRegion);
```

**能力は包むアロケータに合わせる。** `Owns` と `Reset` には `requires OwningAllocator<A>` のような制約を付けました。包むアロケータが `Reset` を持たなければ、`ThreadSafeAllocator` も `Reset` を持ちません。C++20 では、メンバ関数に `requires` 節を付けて、テンプレート引数の能力に応じてメンバ関数の有無を切り替えられます。テストでは `static_assert` で、`SizeClassAllocator` を包んだ場合に `ResettableAllocator` にならないことを確かめています。

**ロックを別のキャッシュラインに置く。** ロックのメンバに `alignas(kCacheLineSize)` を付けて、アロケータの状態とは別のキャッシュラインに置いています。ロックを待っているスレッドがロックの変数を読み続けても、ロックを持っているスレッドが書き込むアロケータの状態のキャッシュラインには影響しません。

**`WithLock`。** 統計を取るときなどに、ロックを取ったまま中のアロケータに触るための関数です。ラムダ式を渡して使います。

```cpp
const bool ok = heap.WithLock([](gmem::TlsfAllocator& tlsf) { return tlsf.Validate(); });
```

## 18.3 ロック粒度とクリティカルセクションの最小化

### 1つのロックの限界

`ThreadSafeAllocator` は、アロケータ全体を1つのロックで守ります。これを**粗い粒度**のロックと呼びます。どのスレッドの確保も解放も、同じロックを取り合うので、スレッドが増えるほど待ち時間が増えます。

ロックの競合を減らす方法は、主に3つあります。

1. **クリティカルセクションを短くする**：ロックを取っている間の処理を減らす。たとえば、`Deallocate(nullptr)` ではロックを取らずに返す（`ThreadSafeAllocator` で実装済み）
2. **ロックを分ける**（細かい粒度）：守るデータを分けて、それぞれに別のロックを付ける
3. **ロックを使わない**：アトミック操作だけで作る（第19章、第20章）、スレッドごとにデータを分ける（第21章、第22章）

### シャーディング

2 の代表的な方法が、**シャーディング**です。アロケータを N 個（シャード）に分け、それぞれに別のロックを付けます。スレッドごとに違うシャードを使えば、ロックの競合は起きません。

`ShardedAllocator<A, Lock, N>` は、N 個のアロケータを作り、スレッドに番号を振って、その番号のシャードから確保します。自分のシャードが尽きたら、他のシャードからも試します。

解放は少し工夫が必要です。別のスレッドが確保したブロックを解放することもあるので、ブロックがどのシャードのものかを探す必要があります。ここでは、各シャードの `Owns` でアドレスの範囲を調べます。

### 2つの失敗

`ShardedAllocator` は、最初の実装では期待どおりに速くなりませんでした。8 スレッドでも、1つのロックで守った場合とほとんど同じ速さだったのです。原因は2つありました。

**失敗 1：持ち主を探すときにロックを取っていた。** 最初の実装の `Deallocate` は、各シャードのロックを順番に取って `Owns` を呼んでいました。これでは、解放のたびに他のスレッドのロックに触ることになり、ロックを分けた意味がありません。

TLSF の `Owns` は、作った後に変わらないアドレスの範囲を比べるだけなので、ロックは要りません。そこで `Owns` はロックを取らずに呼び、持ち主が見つかったシャードのロックだけを取るように直しました。ただし、これは「`Owns` が作った後に変わらないデータだけを読む」という前提に依存します。この前提はヘッダのコメントに明記しました。

**失敗 2：他のシャードを読んでいた。** 1 を直すと、4 スレッドまでは速くなりましたが、まだスレッド数に比例しませんでした。今度の原因は、[第17章](chapter17.md)のフォールスシェアリングです。持ち主を探すとき、常にシャード 0 から順に `Owns` を呼んでいたので、スレッド 3 はシャード 0〜2 の TLSF のオブジェクトを読んでいました。`Owns` が読むアドレスの範囲は変わらないのですが、同じキャッシュラインにある**空きリストの情報**は、そのシャードのスレッドが書き込み続けています。読んでいるだけでも、キャッシュラインの奪い合いに巻き込まれるのです。

ほとんどの解放は、確保したスレッド自身が行います。そこで、**自分のシャードから**探すように直しました。こうすれば、普通の解放では他のシャードのキャッシュラインに一切触れません。

どちらの失敗も、コードを読んでいるだけでは気づきにくく、ベンチマークでスレッドの数を変えて測って初めて分かりました。マルチスレッドの性能は、**必ずスレッドの数を変えて測る**ことが大切です。

## 18.4 テスト

### マルチスレッドのストレステスト

複数のスレッドから使うアロケータのテストには、専用の道具を用意しました。

**`Tests/MultiThreadStress.h`**（新規）

```cpp
#pragma once

// 複数のスレッドから同時にアロケータを使い、壊れないことを確かめるストレステスト。
//   - 各スレッドが、ランダムな大きさの確保と解放を繰り返す
//   - 確保したブロックには模様を書き、解放する前に確かめる（他のスレッドに上書きされていないか）
//   - 一部のブロックは共有の箱に入れ、別のスレッドが解放する（スレッドをまたぐ解放）
// 乱数のシードはスレッドごとに固定するが、スレッドの実行の順番は毎回違うので、結果は再現しない。

#include "TestUtil.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace gmem::test {

struct StressOptions
{
    int threadCount = 8;
    int operationsPerThread = 20'000;
    std::size_t maxSize = 512;
    int crossThreadPercent = 10; // 確保したブロックのうち、別のスレッドに解放を任せる割合
};

struct StressResult
{
    std::uint64_t allocations = 0;
    std::uint64_t failures = 0;     // Allocate が nullptr を返した回数
    std::uint64_t corruptions = 0;  // 模様が壊れていた回数
    std::uint64_t crossThreadFrees = 0;
};

template <class A>
StressResult RunMultiThreadStress(A& allocator, const StressOptions& options = {})
{
    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };

    std::mutex sharedMutex;
    std::vector<Block> shared; // 別のスレッドに解放してもらうブロック
    std::atomic<std::uint64_t> allocations{0};
    std::atomic<std::uint64_t> failures{0};
    std::atomic<std::uint64_t> corruptions{0};
    std::atomic<std::uint64_t> crossThreadFrees{0};
    std::atomic<int> ready{0};

    auto worker = [&](int threadIndex) {
        std::mt19937 rng(1000u + static_cast<std::uint32_t>(threadIndex));
        std::vector<Block> live;

        auto release = [&](const Block& block) {
            if (!CheckPattern(block.ptr, block.size, block.seed))
            {
                corruptions.fetch_add(1, std::memory_order_relaxed);
            }
            allocator.Deallocate(block.ptr);
        };

        // 全スレッドがそろってから始める（同時に動く時間を長くする）
        ready.fetch_add(1);
        while (ready.load() < options.threadCount)
        {
            std::this_thread::yield();
        }

        for (int i = 0; i < options.operationsPerThread; ++i)
        {
            const auto roll = static_cast<int>(rng() % 100);
            if (live.empty() || roll < 50)
            {
                const std::size_t size = 1 + rng() % options.maxSize;
                const auto seed = static_cast<std::uint32_t>(threadIndex * 1'000'000 + i);
                void* ptr = allocator.Allocate(size, kDefaultAlignment);
                if (ptr == nullptr)
                {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                allocations.fetch_add(1, std::memory_order_relaxed);
                FillPattern(ptr, size, seed);
                if (static_cast<int>(rng() % 100) < options.crossThreadPercent)
                {
                    std::lock_guard guard(sharedMutex);
                    shared.push_back({ptr, size, seed});
                }
                else
                {
                    live.push_back({ptr, size, seed});
                }
            }
            else if (roll < 90)
            {
                const std::size_t index = rng() % live.size();
                release(live[index]);
                live[index] = live.back();
                live.pop_back();
            }
            else
            {
                // 共有の箱から、別のスレッドが確保したかもしれないブロックを取り出して解放する
                Block block{};
                {
                    std::lock_guard guard(sharedMutex);
                    if (shared.empty())
                    {
                        continue;
                    }
                    block = shared.back();
                    shared.pop_back();
                }
                release(block);
                crossThreadFrees.fetch_add(1, std::memory_order_relaxed);
            }
        }
        for (const Block& block : live)
        {
            release(block);
        }
    };

    std::vector<std::thread> threads;
    for (int t = 0; t < options.threadCount; ++t)
    {
        threads.emplace_back(worker, t);
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    for (const auto& block : shared)
    {
        if (!CheckPattern(block.ptr, block.size, block.seed))
        {
            corruptions.fetch_add(1, std::memory_order_relaxed);
        }
        allocator.Deallocate(block.ptr);
    }

    return {allocations.load(), failures.load(), corruptions.load(), crossThreadFrees.load()};
}

} // namespace gmem::test
```


`RunMultiThreadStress` は、指定した数のスレッドで、確保と解放をランダムに繰り返します。[第12章](chapter12.md)のストレステストと同じく、ブロックに模様を書き、解放する前に確かめます。さらに、一部のブロックを共有の箱に入れ、**別のスレッドが解放する**ようにしています。ゲームでは、ジョブのワーカーが確保したデータをメインスレッドが解放する、といった**スレッドをまたぐ解放**がよく起きるからです。

全スレッドがそろってから一斉に始めるようにして、同時に動く時間を長くしています。スレッドを作る時間はまちまちなので、何もしないと最初のスレッドが終わる頃に最後のスレッドが始まる、ということが起きるからです。

マルチスレッドのテストは、実行の順番が毎回違うので、**結果が再現しない**ことに注意が必要です。1回通ったからといって、正しいとは限りません。この点は[第23章](chapter23.md)で改めて扱います。

### テストコード

**`Tests/ThreadSafeAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "MultiThreadStress.h"

#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <mutex>

using namespace gmem::literals;

template <class Lock>
using SafeTlsf = gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock>;

static_assert(gmem::Allocator<SafeTlsf<gmem::SrwLock>>);
static_assert(gmem::OwningAllocator<SafeTlsf<gmem::SrwLock>>);
static_assert(gmem::ResettableAllocator<SafeTlsf<gmem::SrwLock>>);
// 包むアロケータが Reset を持たなければ、ThreadSafeAllocator も持たない
static_assert(!gmem::ResettableAllocator<gmem::ThreadSafeAllocator<gmem::SizeClassAllocator>>);

//------------------------------------------------------------------------------
// 共通テスト（1つのスレッドでも、包む前と同じ契約を守る）
//------------------------------------------------------------------------------

namespace {

struct SafeTlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    SafeTlsfEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        return *arena.CreateRegion({.name = "SafeTlsf", .size = kCapacity});
    }

    SafeTlsf<gmem::SrwLock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    SafeTlsf<gmem::SrwLock> allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(ThreadSafeTlsf, AllocatorConformanceTest, ::testing::Types<SafeTlsfEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 複数のスレッドからのストレステスト（ロックの種類ごと）
//------------------------------------------------------------------------------

namespace {

template <class Lock>
class ThreadSafeAllocatorStressTest : public ::testing::Test
{
};

using LockTypes = ::testing::Types<gmem::MutexLock, gmem::SrwLock, gmem::SpinLockPolicy>;

} // namespace

TYPED_TEST_SUITE(ThreadSafeAllocatorStressTest, LockTypes);

TYPED_TEST(ThreadSafeAllocatorStressTest, ConcurrentAllocateAndFree)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 64_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Tlsf", .size = 32_MiB});
    SafeTlsf<TypeParam> allocator(*region);

    const auto result = gmem::test::RunMultiThreadStress(allocator);

    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
    EXPECT_GT(result.crossThreadFrees, 0u);
    // 全部解放されたので、TLSF は1つの空きブロックに戻っている
    EXPECT_TRUE(allocator.WithLock([](gmem::TlsfAllocator& tlsf) { return tlsf.Validate(); }));
    EXPECT_EQ(allocator.UnsafeGet().GetStats().freeBlocks, 1u);
}

TEST(ThreadSafeAllocatorTest, WrapsNonMovableAllocator)
{
    // SizeClassAllocator はムーブできないが、引数を渡して中で作れる
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 64_MiB}).has_value());
    gmem::ArenaRegion* small = *arena.CreateRegion({.name = "Small", .size = 16_MiB});
    gmem::ArenaRegion* large = *arena.CreateRegion({.name = "Large", .size = 16_MiB});
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator> allocator(*small, *large);

    const auto result = gmem::test::RunMultiThreadStress(allocator, {.maxSize = 4096});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
}

//------------------------------------------------------------------------------
// ShardedAllocator
//------------------------------------------------------------------------------

namespace {

constexpr std::size_t kShards = 4;
constexpr const char* kShardNames[kShards] = {"Shard0", "Shard1", "Shard2", "Shard3"};
using ShardedTlsf = gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards>;

} // namespace

static_assert(gmem::OwningAllocator<ShardedTlsf>);

TEST(ShardedAllocatorTest, ConcurrentAllocateAndFreeAcrossShards)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 128_MiB}).has_value());
    ShardedTlsf allocator([&](std::size_t i) {
        return gmem::TlsfAllocator(**arena.CreateRegion({.name = kShardNames[i], .size = 16_MiB}));
    });

    const auto result = gmem::test::RunMultiThreadStress(allocator, {.crossThreadPercent = 30});
    EXPECT_EQ(result.corruptions, 0u);
    EXPECT_EQ(result.failures, 0u);
    for (std::size_t i = 0; i < kShards; ++i)
    {
        EXPECT_TRUE(allocator.UnsafeShard(i).Validate());
        EXPECT_EQ(allocator.UnsafeShard(i).GetStats().usedBlocks, 0u) << i;
    }
}

TEST(ShardedAllocatorTest, FallsBackToOtherShardsWhenFull)
{
    std::vector<std::byte> buffers[kShards];
    for (auto& buffer : buffers)
    {
        buffer.resize(4_KiB);
    }
    ShardedTlsf allocator([&](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); });

    // 1つのスレッドから、1つのシャードの容量を超えて確保する
    std::vector<void*> blocks;
    for (int i = 0; i < 12; ++i)
    {
        void* p = allocator.Allocate(1000);
        ASSERT_NE(p, nullptr) << i;
        blocks.push_back(p);
    }
    for (void* p : blocks)
    {
        allocator.Deallocate(p);
    }
}
```


`ThreadSafeAllocatorStressTest` は、**型付きテスト**（`TYPED_TEST_SUITE`）で、3種類のロックそれぞれについて同じストレステストを実行します。第6章の型パラメータ化テスト（`TYPED_TEST_SUITE_P`）と違い、型の一覧をテストと同じファイルで決める場合は、こちらの書き方が簡単です。

ストレステストの後は、TLSF の `Validate` で内部の構造を確かめ、空きブロックが1つにまとまっている（すべて解放された）ことを確かめます。

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -42,21 +42,23 @@
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
+    <ClInclude Include="include\gmem\Lock.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
+    <ClInclude Include="include\gmem\ThreadSafeAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
@@ -66,12 +68,13 @@
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
+    <ClCompile Include="src\Lock.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -54,18 +54,20 @@
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
+    <ClCompile Include="ThreadSafeAllocatorTests.cpp" />
     <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocatorConformance.h" />
+    <ClInclude Include="MultiThreadStress.h" />
     <ClInclude Include="TestUtil.h" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
     </ProjectReference>
```


## 18.5 ベンチマーク（スレッド数によるスケーリング測定）

複数のスレッドから1つのアロケータを使うベンチマーク `BM_MultiThreadAllocFree` を、共通ベンチマークに追加します。

**`Benchmarks/AllocatorBenchmarks.h`**（変更）

```diff
@@ -339,12 +339,61 @@ void BM_TraceLatency(benchmark::State& state)
     state.counters["p99_ns"] = percentile(0.99);
     state.counters["p99.9_ns"] = percentile(0.999);
     state.counters["max_ns"] = static_cast<double>(ticks.back()) / ticksPerNs;
     state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
 }
 
+//------------------------------------------------------------------------------
+// 複数のスレッドから1つのアロケータを使う：各スレッドが、ゲームらしい大きさのブロックを
+// 16 個確保してから 16 個解放する、を繰り返す。->Threads(n) と ->UseRealTime() を付けて登録する。
+// 環境はスレッド 0 がループの前に作り、ループの後に壊す（ループの始めと終わりで全スレッドがそろう）。
+//------------------------------------------------------------------------------
+
+template <class Env>
+void BM_MultiThreadAllocFree(benchmark::State& state)
+{
+    static Env* s_env = nullptr;
+    if (state.thread_index() == 0)
+    {
+        s_env = new Env();
+    }
+
+    constexpr int kBlocks = 16;
+    std::vector<std::uint32_t> sizes(1024);
+    std::mt19937 rng(static_cast<std::uint32_t>(state.thread_index()));
+    for (auto& size : sizes)
+    {
+        size = SampleGameLikeSize(rng);
+    }
+    void* blocks[kBlocks];
+    std::size_t cursor = 0;
+
+    for (auto _ : state)
+    {
+        auto& allocator = s_env->Get();
+        for (int i = 0; i < kBlocks; ++i)
+        {
+            blocks[i] = allocator.Allocate(sizes[(cursor + static_cast<std::size_t>(i)) % sizes.size()],
+                                           kDefaultAlignment);
+        }
+        benchmark::DoNotOptimize(blocks);
+        for (int i = 0; i < kBlocks; ++i)
+        {
+            allocator.Deallocate(blocks[i]);
+        }
+        cursor += kBlocks;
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


各スレッドは、ゲームらしい大きさのブロックを 16 個確保してから 16 個解放する、を繰り返します。アロケータの環境は、スレッド 0 がループの前に作り、ループの後に壊します。Google Benchmark は、ループの始めと終わりで全スレッドをそろえる（バリア）ので、他のスレッドがループに入る時点では、環境はできあがっています。

**`Benchmarks/ThreadSafeAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <memory>
#include <utility>

using namespace gmem::literals;

namespace {

// TLSF をロックで包んだ環境
template <class Lock>
struct SafeTlsfEnv
{
    SafeTlsfEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        return *arena.CreateRegion({.name = "Tlsf", .size = 64_MiB, .prefault = true});
    }

    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock> allocator;
};

// サイズクラスアロケータを SRW ロックで包んだ環境
struct SafeSizeClassEnv
{
    SafeSizeClassEnv() : regions(MakeRegions(arena)), allocator(*regions.first, *regions.second) {}

    static std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> MakeRegions(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        return {small, large};
    }

    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> regions;
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock> allocator;
};

// TLSF を 8 個のシャードに分けた環境
struct ShardedTlsfEnv
{
    static constexpr std::size_t kShards = 8;
    static constexpr const char* kNames[kShards] = {"S0", "S1", "S2", "S3", "S4", "S5", "S6", "S7"};

    ShardedTlsfEnv() : arena(MakeArena()), allocator([this](std::size_t i) {
        return gmem::TlsfAllocator(**arena->CreateRegion({.name = kNames[i], .size = 16_MiB, .prefault = true}));
    })
    {
    }

    static std::unique_ptr<gmem::MemoryArena> MakeArena()
    {
        auto result = std::make_unique<gmem::MemoryArena>();
        (void)result->Initialize({.reserveSize = 256_MiB});
        return result;
    }

    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards>& Get()
    {
        return allocator;
    }

    std::unique_ptr<gmem::MemoryArena> arena;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

} // namespace

using gmem::bench::BM_MultiThreadAllocFree;
using gmem::bench::MallocEnv;

#define GMEM_MT_BENCHMARK(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadAllocFree, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_MT_BENCHMARK(MallocEnv);
// ロックのコストを見るための比較。NullLock は複数のスレッドから使えないので 1 スレッドだけ
BENCHMARK_TEMPLATE(BM_MultiThreadAllocFree, SafeTlsfEnv<gmem::NullLock>)->Threads(1)->UseRealTime();
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::MutexLock>);
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::SrwLock>);
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::SpinLockPolicy>);
GMEM_MT_BENCHMARK(SafeSizeClassEnv);
GMEM_MT_BENCHMARK(ShardedTlsfEnv);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -52,12 +52,13 @@
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="ThreadSafeAllocatorBenchmarks.cpp" />
     <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
   </ItemGroup>
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_MultiThreadAllocFree" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

全スレッドの合計の、1秒あたりの確保と解放の回数（M/s）です。大きいほど速い。

| 環境 | 1 スレッド | 2 スレッド | 4 スレッド | 8 スレッド |
|---|---|---|---|---|
| `malloc` | 20.5 | 30.6 | 43.5 | 58.3 |
| TLSF + `NullLock`（参考） | 55.4 | ― | ― | ― |
| TLSF + `std::mutex` | 29.1 | 29.6 | 22.2 | 14.5 |
| TLSF + `SrwLock` | 31.7 | 31.9 | 23.9 | 16.0 |
| TLSF + `SpinLock` | 31.3 | 22.6 | 17.7 | 13.9 |
| サイズクラス + `SrwLock` | 42.2 | 37.7 | 29.0 | 17.8 |
| **TLSF × 8 シャード + `SrwLock`** | 30.3 | **59.2** | **114.8** | **144.4** |

### 結果の読み方

**ロックのコストだけで、速さが半分近くになる。** 1 スレッドでも、`NullLock`（55.4 M/s）と `SrwLock`（31.7 M/s）では大きな差があります。競合がなくても、ロックを取って放すたびに 2 回のアトミック操作が必要だからです。TLSF の確保と解放はそれぞれ十数ナノ秒しかかからないので、ロックの約 7ns が無視できない割合になります。

**1つのロックでは、スレッドを増やすほど遅くなる。** ロックの種類によらず、8 スレッドでは 1 スレッドの半分程度の合計の速さしか出ません。スレッドを増やすと、ロックの奪い合いとキャッシュラインのピンポンが増え、かえって遅くなるのです。8 スレッドでは、`malloc` の 4 分の 1 程度の速さしか出ていません。

**`malloc` はスレッドを増やすと速くなる。** Windows のヒープ（低断片化ヒープ）は、スレッドの競合を減らすために、内部の管理情報を CPU ごとに分けるなどの工夫をしています。1 スレッドでは遅い `malloc` が、8 スレッドでは1つのロックで守った自作のアロケータより速くなりました。

**シャーディングはスレッドの数に比例して速くなる。** 8 シャードの TLSF は、4 スレッドまでほぼ比例して速くなり、8 スレッドで 144 M/s に達しました。1つのロックの約 9 倍、`malloc` の約 2.5 倍です。8 スレッドで比例から外れているのは、同じ物理コアの2つのハイパースレッドに、2 つのスレッドが載ることがあるためと考えられます。

## 18.6 使いどころ

| 方法 | 向いている場面 |
|---|---|
| `ThreadSafeAllocator`（1つのロック） | 確保の頻度が低い、またはスレッドの数が少ない場面。既存のアロケータを手軽にスレッドセーフにしたいとき |
| `ShardedAllocator` | 多数のスレッドが頻繁に確保する場面。メモリをシャードの数だけ分けるので、シャードごとの予算に注意 |
| ロックを使わない方法（第19〜22章） | 確保が非常に頻繁で、ロックのコストそのものが問題になる場面 |

シャーディングの欠点は、**メモリが分かれる**ことです。あるシャードの空きは、他のシャードからは使いにくくなります（本書の実装では、自分のシャードが尽きたときだけ他のシャードを試します）。スレッドごとの使用量に大きな偏りがある場合は、シャードの容量を大きめに取る必要があります。

## まとめ

- ポリシーベース設計で、どんなアロケータでもロックで包める `ThreadSafeAllocator<A, Lock>` を作った。ロックの種類はテンプレート引数で選び、実行時のコストはかからない
- 包むアロケータの能力に合わせて、`requires` 節でメンバ関数の有無を切り替えた
- 1つのロックでは、スレッドを増やすほど遅くなった。8 スレッドでは `malloc` の 4 分の 1 程度
- アロケータをシャードに分けてロックの粒度を細かくすると、スレッドの数に比例して速くなった。ただし、持ち主を探すときにロックを取らないこと、他のスレッドのデータを読まないことが必要だった
- マルチスレッドの性能は、必ずスレッドの数を変えて測る
