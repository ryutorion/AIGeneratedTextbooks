# 第17章 並行処理の基礎

[← 前章：再配置可能ヒープとデフラグメンテーション](chapter16.md) ｜ [目次へ戻る](README.md) ｜ [次章：ロックによるスレッドセーフ化 →](chapter18.md)

第3部では、複数のスレッドから同時に使えるアロケータを作ります。現代のゲームエンジンは、ジョブシステムで処理を多数のワーカースレッドに分散させます。ワーカーの中で確保するたびにメインスレッドに頼んでいては並列化の意味がないので、アロケータもスレッドセーフである必要があります。

マルチスレッドのアロケータを作るには、C++ のメモリモデル、アトミック操作、キャッシュの一貫性の仕組みを理解しておく必要があります。本章では、第18章以降で使う知識を、学習テストと学習ベンチマークで確かめながら整理します。

## 17.1 `std::atomic` とメモリオーダー

### データ競合

2つのスレッドが同じメモリに同時にアクセスし、少なくとも一方が書き込みで、どちらもアトミックでない場合、これを**データ競合**（data race）と呼びます。C++ では、データ競合は**未定義動作**です。「値が少しずれる」程度では済まず、コンパイラの最適化によって、まったく予想外の動作になることがあります。

`std::atomic<T>` への読み書きは、データ競合になりません。x64 では、64 ビットまでのアトミックは、ロックを使わない CPU の命令（`lock xadd`、`lock cmpxchg` など）で実現されます（学習テストの `AtomicsUpTo64BitsAreLockFree`）。

### メモリオーダー

アトミック操作には、**メモリオーダー**を指定できます。メモリオーダーは「この操作の前後の、他のメモリ操作の順番を、他のスレッドからどう見せるか」を決めるものです。

| メモリオーダー | 保証 | 主な用途 |
|---|---|---|
| `relaxed` | その変数への操作がアトミックであることだけ。他の変数との順番は保証しない | カウンタ、統計 |
| `acquire`（読み込み） | この読み込みより**後**の読み書きが、前に移動しない | ロックを取る、フラグを確かめてからデータを読む |
| `release`（書き込み） | この書き込みより**前**の読み書きが、後に移動しない | ロックを放す、データを書いてからフラグを立てる |
| `acq_rel` | 両方 | 読んで書く操作（`exchange`、CAS）でロックの受け渡しをする |
| `seq_cst` | すべてのスレッドで、すべての `seq_cst` 操作の順番が一致する（既定） | 迷ったとき |

最も大切なのは、**release と acquire の組**です。

```cpp
// スレッド A（書き手）
data = 42;                                       // 1. データを書く
ready.store(true, std::memory_order_release);    // 2. フラグを立てる

// スレッド B（読み手）
while (!ready.load(std::memory_order_acquire)) {} // 3. フラグが立つのを待つ
assert(data == 42);                               // 4. データは必ず見える
```

release の書き込みを、acquire の読み込みが読んだとき、書き込みより前の操作（1）は、読み込みより後の操作（4）から必ず見えます。これを「同期する」（synchronizes-with）と言います。ロックの実装も、フリーリストの受け渡しも、すべてこの仕組みの上に作られています（学習テストの `ReleaseAcquireMessagePassing`）。

x64 の CPU は、もともと読み込みと書き込みの順番をほとんど入れ替えないので、acquire と release は追加の命令なしで実現されます。それでもメモリオーダーを正しく書く必要があるのは、**コンパイラ**も順番を入れ替えるからです。また、ARM などの他の CPU では、メモリオーダーに応じた命令が必要になります。

## 17.2 CAS（Compare-And-Swap）と ABA 問題

### CAS

`compare_exchange_weak(expected, desired)` は、「値が `expected` なら `desired` に書き換える。違えば失敗して、`expected` に今の値を入れる」という操作を、アトミックに行います。CAS は、ロックを使わないデータ構造（ロックフリー）の基本の部品です。

CAS は普通、ループの中で使います。

```cpp
int current = maximum.load();
while (value > current && !maximum.compare_exchange_weak(current, value))
{
    // 失敗したら、current に最新の値が入っているので、比べ直す
}
```

`_weak` 版は、値が一致していても失敗することがある（spurious failure）代わりに、一部の CPU で速くなります。ループの中で使うなら `_weak` で十分です（学習テストの `CompareExchangeLoop`）。

### ABA 問題

CAS には、有名な落とし穴があります。**ABA 問題**です。

ロックフリーのスタック（[第20章](chapter20.md)で作るプールのフリーリスト）の Pop を考えます。

```cpp
Node* old = head.load();
Node* next = old->next;
head.compare_exchange_weak(old, next); // 先頭がまだ old なら、next に付け替える
```

ここで、次の順番で処理が進んだとします。

1. スレッド 1：先頭 A と、その次 B を読む。ここで中断される
2. スレッド 2：A を Pop し、B を Pop し、A を Push し直す。スタックは A → C になる
3. スレッド 1：再開する。先頭は（また）A なので、CAS は**成功する**。先頭を B に付け替える

先頭が、すでに Pop されて使用中の B になってしまいました。C はスタックから失われ、B は2つのスレッドに使われることになります。CAS は「値が同じか」しか確かめないので、「A → 別の値 → A」と変化したことに気づけないのです。

学習テストの `AbaProblemCorruptsNaiveLockFreeStack` では、この手順を1つのスレッドで順番に再現し、CAS が成功してスタックが壊れることを確かめています。本物のスレッドでこの順番を起こすのは難しく、テストで再現しにくいことも、ABA 問題が厄介な理由です。対策は[第20章](chapter20.md)で実装します。

## 17.3 フォールスシェアリングと `std::hardware_destructive_interference_size`

### キャッシュの一貫性

各 CPU コアは自分のキャッシュを持っています。あるコアがキャッシュラインに書き込むと、他のコアのキャッシュにある同じキャッシュラインは無効になり、次に読むときにメモリ（または書き込んだコアのキャッシュ）から取り直す必要があります。これを**キャッシュの一貫性**（cache coherence）の仕組みと呼びます。

複数のコアが同じキャッシュラインに書き込み続けると、キャッシュラインがコアの間を行ったり来たりします（ピンポン）。1回の移動には数十〜百ナノ秒かかります。

### フォールスシェアリング

スレッドどうしが**同じ変数**を共有していなくても、変数が**同じキャッシュライン**にあれば、このピンポンが起きます。これを**フォールスシェアリング**（偽の共有）と呼びます。

```cpp
std::atomic<std::uint64_t> counters[8]; // 8 個 × 8 バイト = 64 バイト：全部が1つのキャッシュラインに入る
// スレッド i は counters[i] だけを増やす。共有はしていないのに、遅い
```

対策は、スレッドごとのデータを**キャッシュラインの境界に置く**ことです。C++17 からは、キャッシュラインの大きさを `std::hardware_destructive_interference_size` で取得できます（[第4章](chapter04.md)の `kCacheLineSize`）。本章では、型をキャッシュラインに合わせて置く `CacheAligned<T>` を用意しました（`SpinLock.h` の前半）。

## 17.4 ロックの種類

アロケータをスレッドセーフにする最も簡単な方法は、ロックで守ることです。Windows の C++ では、主に次の3種類のロックが使えます。

| ロック | 仕組み |
|---|---|
| `std::mutex` | 標準のロック。MSVC の実装は、内部で Windows の SRW ロックを使う |
| `SRWLOCK` | Windows のスリム リーダー/ライター ロック。少しの間回って待ち、それでも取れなければ OS に眠らせてもらう |
| スピンロック | 取れるまで回り続けて待つ。OS を呼ばない |

### `SpinLock` の実装

スピンロックは単純に見えて、正しく速く作るにはいくつかの工夫が必要です。

**`Allocators/include/gmem/SpinLock.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"

#include <immintrin.h>

#include <atomic>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// CacheAligned<T>
//   T をキャッシュライン（64 バイト）の境界に置き、大きさもキャッシュラインの倍数にする。
//   スレッドごとのデータを配列に並べるときに、フォールスシェアリングを防ぐ。
//------------------------------------------------------------------------------

template <class T>
struct alignas(kCacheLineSize) CacheAligned
{
    T value{};
};

//------------------------------------------------------------------------------
// SpinLock
//   ロックが取れるまで、OS に眠らされずに回り続けて待つロック。
//   クリティカルセクションが非常に短い（数十ナノ秒程度）ときに、std::mutex より速い。
//   - 読んでから書く（test-and-test-and-set）：空くまでは読むだけにして、キャッシュラインの奪い合いを減らす
//   - _mm_pause：待っている間、CPU に「回っている」ことを伝え、電力と同じコアの他のスレッドへの影響を減らす
//   - 長く待つときは std::atomic::wait で OS に眠らせてもらう
//------------------------------------------------------------------------------

class SpinLock
{
public:
    void lock() noexcept
    {
        for (;;)
        {
            // まず書き込みを試す。取れれば終わり（競合がないときの速い経路）
            if (!m_locked.exchange(true, std::memory_order_acquire))
            {
                return;
            }
            // 取れなければ、空くまで読むだけで待つ。待つ間隔を倍々に広げて（指数バックオフ）、
            // 空いた瞬間に全員が一斉に書き込みに行くのを避ける
            std::uint32_t spins = 0;
            std::uint32_t backoff = 1;
            while (m_locked.load(std::memory_order_relaxed))
            {
                if (spins < kSpinsBeforeWait)
                {
                    for (std::uint32_t i = 0; i < backoff; ++i)
                    {
                        _mm_pause();
                    }
                    spins += backoff;
                    backoff = backoff < kMaxBackoff ? backoff * 2 : kMaxBackoff;
                }
                else
                {
                    m_locked.wait(true, std::memory_order_relaxed); // 長く待つなら眠る
                }
            }
        }
    }

    [[nodiscard]] bool try_lock() noexcept
    {
        return !m_locked.load(std::memory_order_relaxed) && !m_locked.exchange(true, std::memory_order_acquire);
    }

    void unlock() noexcept
    {
        m_locked.store(false, std::memory_order_release);
        m_locked.notify_one(); // 眠っているスレッドがいれば起こす
    }

private:
    static constexpr std::uint32_t kSpinsBeforeWait = 4096;
    static constexpr std::uint32_t kMaxBackoff = 64;

    std::atomic<bool> m_locked{false};
};

} // namespace gmem
```


**test-and-test-and-set。** 待つ間に `exchange`（書き込み）を繰り返すと、待っている全スレッドがキャッシュラインを奪い合います。そこで、空くまでは `load`（読み込み）だけで待ち、空いたのを見てから `exchange` を試します。読み込みだけなら、キャッシュラインは各コアで共有されたままなので、ピンポンが起きません。

**`_mm_pause`。** 回っている間に `pause` 命令を実行すると、CPU は「スピンループの中にいる」ことを知り、消費電力を下げ、同じ物理コアのもう一方のハイパースレッドに実行の機会を譲ります。

**指数バックオフ。** ロックが空いた瞬間に、待っている全スレッドが一斉に `exchange` を試すと、また奪い合いになります。待つ間隔（`pause` の回数）を倍々に広げて、試すタイミングをばらけさせます。

**長く待つなら眠る。** 回り続けると CPU を浪費し、ロックを持っているスレッドが同じコアで動けない場合には、むしろ遅くなります。一定時間回っても取れなければ、C++20 の `std::atomic::wait` で OS に眠らせてもらいます。`unlock` では `notify_one` で眠っているスレッドを起こします。

`lock` / `try_lock` / `unlock` という名前は、標準ライブラリの要件（*Lockable*）に合わせたものです。こうしておけば、`std::lock_guard` や `std::scoped_lock` でそのまま使えます。

## 17.5 `thread_local` のコスト

`thread_local` を付けた変数は、スレッドごとに別々の実体を持ちます。[第21章](chapter21.md)のスレッドローカルキャッシュで使います。Windows の x64 では、`thread_local` の変数へのアクセスは、TEB（スレッドの情報のブロック）からスレッドローカル記憶域の配列をたどって行われ、普通のグローバル変数より数命令多くかかります。

## 17.6 学習テストと学習ベンチマーク

**`Tests/Learning/ConcurrencyTests.cpp`**（新規）

```cpp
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
```


**`Benchmarks/Learning/ConcurrencyBenchmarks.cpp`**（新規）

```cpp
// 第17章の学習ベンチマーク：フォールスシェアリング、アトミック、ロック、thread_local のコストを確かめる。

#include "gmem/SpinLock.h"

#include <benchmark/benchmark.h>

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace {

constexpr int kMaxThreads = 16;

// 隣り合ったカウンタ（8 個で1つのキャッシュラインを共有する）
std::atomic<std::uint64_t> g_packedCounters[kMaxThreads];
// キャッシュラインごとに分けたカウンタ
gmem::CacheAligned<std::atomic<std::uint64_t>> g_paddedCounters[kMaxThreads];

} // namespace

//------------------------------------------------------------------------------
// フォールスシェアリング：各スレッドが「自分のカウンタ」だけをアトミックに増やす。
// 共有しているデータはないのに、カウンタが同じキャッシュラインにあると遅くなる
//------------------------------------------------------------------------------

static void BM_FalseSharing_Packed(benchmark::State& state)
{
    std::atomic<std::uint64_t>& counter = g_packedCounters[state.thread_index()];
    for (auto _ : state)
    {
        counter.fetch_add(1, std::memory_order_relaxed);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_FalseSharing_Packed)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

static void BM_FalseSharing_Padded(benchmark::State& state)
{
    std::atomic<std::uint64_t>& counter = g_paddedCounters[state.thread_index()].value;
    for (auto _ : state)
    {
        counter.fetch_add(1, std::memory_order_relaxed);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_FalseSharing_Padded)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

//------------------------------------------------------------------------------
// アトミックの競合：全スレッドが1つのカウンタを fetch_add する
//------------------------------------------------------------------------------

static std::atomic<std::uint64_t> g_sharedCounter{0};

static void BM_AtomicFetchAdd_Shared(benchmark::State& state)
{
    for (auto _ : state)
    {
        g_sharedCounter.fetch_add(1, std::memory_order_relaxed);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_AtomicFetchAdd_Shared)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

//------------------------------------------------------------------------------
// ロックの種類による違い：非常に短いクリティカルセクション（カウンタを 1 増やす）を守る
//------------------------------------------------------------------------------

namespace {

std::uint64_t g_lockedCounter = 0;
std::mutex g_mutex;
SRWLOCK g_srwLock = SRWLOCK_INIT;
gmem::SpinLock g_spinLock;

} // namespace

static void BM_Lock_StdMutex(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::lock_guard guard(g_mutex);
        ++g_lockedCounter;
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Lock_StdMutex)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

static void BM_Lock_SRWLock(benchmark::State& state)
{
    for (auto _ : state)
    {
        ::AcquireSRWLockExclusive(&g_srwLock);
        ++g_lockedCounter;
        ::ReleaseSRWLockExclusive(&g_srwLock);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Lock_SRWLock)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

static void BM_Lock_SpinLock(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::lock_guard guard(g_spinLock);
        ++g_lockedCounter;
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Lock_SpinLock)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

//------------------------------------------------------------------------------
// thread_local のコスト：普通のグローバル変数と比べる
//------------------------------------------------------------------------------

namespace {

thread_local std::uint64_t t_counter = 0;
std::uint64_t g_counter = 0;

GMEM_NOINLINE void IncrementThreadLocal()
{
    ++t_counter;
}

GMEM_NOINLINE void IncrementGlobal()
{
    ++g_counter;
}

} // namespace

static void BM_ThreadLocal_Increment(benchmark::State& state)
{
    for (auto _ : state)
    {
        IncrementThreadLocal();
    }
    benchmark::DoNotOptimize(t_counter);
}
BENCHMARK(BM_ThreadLocal_Increment);

static void BM_Global_Increment(benchmark::State& state)
{
    for (auto _ : state)
    {
        IncrementGlobal();
    }
    benchmark::DoNotOptimize(g_counter);
}
BENCHMARK(BM_Global_Increment);
```


Google Benchmark の `->Threads(n)` を指定すると、ベンチマークの関数が n 個のスレッドで同時に実行されます。`state.thread_index()` で、自分が何番目のスレッドかが分かります。`->UseRealTime()` を付けると、CPU 時間ではなく経過時間で測ります。複数のスレッドのベンチマークでは、待ち（眠っている時間）も含めて測る必要があるので、経過時間を使います。

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -49,12 +49,13 @@
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
+    <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -44,12 +44,13 @@
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="BuddyAllocatorTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
+    <ClCompile Include="Learning\ConcurrencyTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -43,12 +43,13 @@
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
+    <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="FalseSharing|AtomicFetchAdd|BM_Lock_|ThreadLocal_|Global_Inc"
```

**フォールスシェアリング**（1秒あたりの増加の回数、全スレッドの合計）

| スレッド数 | 隣り合ったカウンタ | キャッシュラインで分けたカウンタ |
|---|---|---|
| 1 | 275 M/s | 279 M/s |
| 2 | 109 M/s | 552 M/s |
| 4 | 109 M/s | 1,085 M/s |
| 8 | 126 M/s | 2,155 M/s |

キャッシュラインで分けたカウンタは、スレッドの数にほぼ比例して速くなりました。隣り合ったカウンタは、2 スレッドで**かえって遅く**なり、8 スレッドでも 1 スレッドの半分以下です。8 スレッドでの差は約 17 倍です。各スレッドは自分のカウンタしか触っていないのに、です。全スレッドが1つのカウンタを `fetch_add` する場合（`BM_AtomicFetchAdd_Shared`、8 スレッドで 116 M/s）と、ほぼ同じ遅さになっています。**フォールスシェアリングは、本物の共有と同じだけ遅い**のです。

**ロック**（1回のロックと解除にかかる時間。スレッドごとの値）

| スレッド数 | `std::mutex` | `SRWLOCK` | `SpinLock` |
|---|---|---|---|
| 1（競合なし） | 11.6 ns | 10.7 ns | 9.6 ns |
| 2 | 25.2 ns | 19.3 ns | 41.5 ns |
| 4 | 64.2 ns | 52.5 ns | 99.3 ns |
| 8 | 235 ns | 167 ns | 269 ns |

競合がないときは、どのロックも約 10ns でほとんど差がありません。競合があると、自作の `SpinLock` は SRW ロックより遅くなりました。最初の版（指数バックオフなし）では、8 スレッドで 577ns と、さらに倍以上遅かったので、バックオフで大きく改善はしています。それでも、OS が提供する SRW ロックは、回る時間と眠るタイミングがよく調整されていて、自作のスピンロックより競合に強いのです。

教訓は、**ロックは、まず OS や標準ライブラリのものを使う**ことです。スピンロックが有利なのは、クリティカルセクションが極端に短く、競合がほとんどない場面に限られます。そして、どんなロックでも、**競合が増えると遅くなる**ことに変わりはありません。第19章以降では、ロックそのものを使わない方法（アトミック操作だけで作る、スレッドごとにデータを分ける）を考えます。

**`thread_local`**：関数を呼んでカウンタを増やす処理で、`thread_local` は 1.56ns、グローバル変数は 1.51ns でした。違いはわずかです。

## まとめ

- データ競合は未定義動作。スレッド間で共有する変数は、`std::atomic` にするかロックで守る
- release の書き込みと acquire の読み込みの組で、スレッド間のデータの受け渡しを同期する
- CAS は「値が同じか」しか確かめないので、A → B → A と変化したことに気づけない（ABA 問題）
- 別々の変数でも、同じキャッシュラインにあれば奪い合いになる（フォールスシェアリング）。スレッドごとのデータは `CacheAligned` でキャッシュラインに分ける。8 スレッドで約 17 倍の差があった
- スピンロックは、test-and-test-and-set、`_mm_pause`、指数バックオフ、`std::atomic::wait` で作る。それでも競合下では SRW ロックに及ばなかった
