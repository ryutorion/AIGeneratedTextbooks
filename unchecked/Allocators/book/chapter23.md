# 第23章 マルチスレッドアロケータの検証

[← 前章：ジョブシステムと連携するアロケータ](chapter22.md) ｜ [目次へ戻る](README.md) ｜ [次章：標準ライブラリとの統合 →](chapter24.md)

第3部の最後に、ここまで作ったマルチスレッドのアロケータを、同じ方法で横並びに**検証**します。マルチスレッドのコードのバグは、特定のタイミングでしか起きず、再現も難しいので、シングルスレッドのコードとは違う検証の考え方が必要です。本章では、ストレステストの設計、乱数の種の管理、AddressSanitizer による検証、そしてスループットと**1回ごとの時間の分布**の測り方と読み方をまとめます。

## 23.1 ストレステストの書き方

### ストレステストの3つの要素

[第18章](chapter18.md)で作った `RunMultiThreadStress` は、マルチスレッドのアロケータのストレステストに必要な3つの要素を持っています。

1. **ランダムな操作**：大きさ、確保と解放の順番、スレッドをまたぐ解放をランダムに混ぜる。手で書いたテストでは思いつかない組み合わせを試せる
2. **壊れたことを検出する仕組み**：ブロックごとに違う模様を書き、解放する前に確かめる。2つのスレッドに同じブロックが渡されていれば、模様が上書きされて検出できる
3. **同時に動く時間を長くする**：全スレッドがそろってから一斉に始める

これに加えて、テストの最後には、アロケータの内部の状態を確かめます（TLSF の `Validate`、プールの空きブロックの数、など）。全部を解放したのに空きブロックの数が合わなければ、どこかでブロックが失われたか、二重に戻されたことが分かります。

### 横並びのテスト

本章では、第3部で作ったすべてのマルチスレッドのアロケータを、同じストレステストで検証する型付きテストを書きました。

**`Tests/MultiThreadVerificationTests.cpp`**（新規）

```cpp
// 第23章：マルチスレッドのアロケータを、同じストレステストで横並びに検証する。
// 乱数の種を変えながら何回も繰り返し、失敗したら種を表示する。

#include "MultiThreadStress.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

//------------------------------------------------------------------------------
// 検証する環境。どれも Get() でアロケータを返し、Check() で後片付けと最後の確認をする
//------------------------------------------------------------------------------

struct LockedTlsfEnv
{
    static constexpr std::size_t kMaxSize = 4096;

    LockedTlsfEnv() : buffer(32_MiB), allocator(buffer.data(), buffer.size()) {}

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_TRUE(allocator.WithLock([](gmem::TlsfAllocator& tlsf) { return tlsf.Validate(); }));
        EXPECT_EQ(allocator.UnsafeGet().GetStats().usedBlocks, 0u);
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock> allocator;
};

struct ShardedTlsfEnv
{
    static constexpr std::size_t kMaxSize = 4096;
    static constexpr std::size_t kShards = 8;

    ShardedTlsfEnv()
        : buffers(kShards, std::vector<std::byte>(8_MiB)),
          allocator([this](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); })
    {
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        for (std::size_t i = 0; i < kShards; ++i)
        {
            EXPECT_TRUE(allocator.UnsafeShard(i).Validate());
            EXPECT_EQ(allocator.UnsafeShard(i).GetStats().usedBlocks, 0u);
        }
    }

    std::vector<std::vector<std::byte>> buffers;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

struct LockedSizeClassEnv
{
    static constexpr std::size_t kMaxSize = 8192;

    LockedSizeClassEnv() : regions(MakeRegions(arena)), allocator(*regions.first, *regions.second) {}

    static std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> MakeRegions(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 32_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 32_MiB});
        return {small, large};
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_TRUE(allocator.WithLock([](gmem::SizeClassAllocator& a) { return a.LargeAllocator().Validate(); }));
    }

    gmem::MemoryArena arena;
    std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> regions;
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock> allocator;
};

struct LockFreePoolEnv
{
    static constexpr std::size_t kMaxSize = 256;

    LockFreePoolEnv()
        : buffer(8_MiB), metadata(gmem::LockFreePool::MetadataSize(8_MiB / 256)),
          allocator(buffer.data(), buffer.size(), 256, 16, metadata.data(), metadata.size())
    {
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_EQ(allocator.CountFreeBlocksUnsafe(), allocator.BlockCount());
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool allocator;
};

struct ThreadCachedPoolEnv
{
    static constexpr std::size_t kMaxSize = 256;

    ThreadCachedPoolEnv() : buffer(8_MiB), metadata(gmem::ThreadCachedPool::MetadataSize(8_MiB / 256))
    {
        allocator.emplace(buffer.data(), buffer.size(), 256, 16, metadata.data(), metadata.size());
    }

    auto& Get()
    {
        return *allocator;
    }

    void Check()
    {
        allocator->FlushAllUnsafe();
        EXPECT_EQ(allocator->DepotFreeCount(), allocator->BlockCount());
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> allocator;
};

struct AtomicLinearEnv
{
    static constexpr std::size_t kMaxSize = 512;

    AtomicLinearEnv() : buffer(256_MiB), allocator(buffer.data(), buffer.size()) {}

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        allocator.Reset(); // 個別の解放はできないので、最後にまとめて解放する
        EXPECT_EQ(allocator.Used(), 0u);
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

template <class Env>
class MultiThreadVerificationTest : public ::testing::Test
{
};

using Environments = ::testing::Types<LockedTlsfEnv, ShardedTlsfEnv, LockedSizeClassEnv, LockFreePoolEnv,
                                      ThreadCachedPoolEnv, AtomicLinearEnv>;

} // namespace

TYPED_TEST_SUITE(MultiThreadVerificationTest, Environments);

TYPED_TEST(MultiThreadVerificationTest, StressWithManySeeds)
{
    const int rounds = gmem::test::StressRounds();
    const std::uint32_t firstSeed = gmem::test::StressSeed();

    for (int round = 0; round < rounds; ++round)
    {
        const std::uint32_t seed = firstSeed + static_cast<std::uint32_t>(round) * 100;
        // 失敗したときに、どの種だったかが表示される
        SCOPED_TRACE(::testing::Message() << "GMEM_STRESS_SEED=" << seed);

        auto env = std::make_unique<TypeParam>();
        const auto result = gmem::test::RunMultiThreadStress(
            env->Get(), {.maxSize = TypeParam::kMaxSize, .crossThreadPercent = 20, .seed = seed});

        EXPECT_EQ(result.corruptions, 0u);
        EXPECT_EQ(result.failures, 0u);
        EXPECT_GT(result.crossThreadFrees, 0u);
        env->Check();
        if (::testing::Test::HasFailure())
        {
            break; // 最初に失敗した種で止める
        }
    }
}
```


各アロケータは「環境」クラスにまとめ、`Get()` でアロケータを返し、`Check()` で後片付けと最後の確認をします。

| 環境 | 最後の確認 |
|---|---|
| ロックで守った TLSF | `Validate` が通り、使用中のブロックが 0 |
| シャーディングした TLSF | 全シャードで `Validate` が通り、使用中のブロックが 0 |
| ロックで守ったサイズクラス | 大きな確保の TLSF の `Validate` が通る |
| ロックフリープール | 空きブロックの数がブロックの総数と一致する |
| スレッドローカルキャッシュ | 全スロットの在庫を回収した後、倉庫の空きの数がブロックの総数と一致する |
| アトミックリニア | `Reset` の後、使用量が 0 |

## 23.2 再現性のあるテストのためのシード管理

### 結果は再現しない、という前提

マルチスレッドのテストでは、乱数の種を固定しても、**スレッドの実行の順番は毎回違う**ので、結果は再現しません。ある実行では通り、ある実行では失敗する、ということが起きます。それでも、種を管理することには意味があります。

- 種が同じなら、各スレッドが行う**操作の並び**は同じになる。失敗した種で何度も繰り返せば、同じ種類のタイミングの問題を再び起こせる可能性が高い
- 種を変えれば、違う操作の並びを試せる。多くの種で試すほど、まれなバグに当たる可能性が高くなる

### 環境変数で回数と種を変える

テストの繰り返しの回数と最初の種は、環境変数で変えられるようにしました。

**`Tests/MultiThreadStress.h`**（変更）

```diff
@@ -5,16 +5,19 @@
 //   - 確保したブロックには模様を書き、解放する前に確かめる（他のスレッドに上書きされていないか）
 //   - 一部のブロックは共有の箱に入れ、別のスレッドが解放する（スレッドをまたぐ解放）
 // 乱数のシードはスレッドごとに固定するが、スレッドの実行の順番は毎回違うので、結果は再現しない。
 
 #include "TestUtil.h"
 
+#include "gmem/Alignment.h"
+
 #include <gtest/gtest.h>
 
 #include <atomic>
 #include <cstddef>
+#include <cstdlib>
 #include <cstdint>
 #include <mutex>
 #include <random>
 #include <thread>
 #include <vector>
 
@@ -23,12 +26,13 @@ namespace gmem::test {
 struct StressOptions
 {
     int threadCount = 8;
     int operationsPerThread = 20'000;
     std::size_t maxSize = 512;
     int crossThreadPercent = 10; // 確保したブロックのうち、別のスレッドに解放を任せる割合
+    std::uint32_t seed = 1000;   // 乱数の種。スレッド i は seed + i を使う
 };
 
 struct StressResult
 {
     std::uint64_t allocations = 0;
     std::uint64_t failures = 0;     // Allocate が nullptr を返した回数
@@ -52,13 +56,13 @@ StressResult RunMultiThreadStress(A& allocator, const StressOptions& options = {
     std::atomic<std::uint64_t> failures{0};
     std::atomic<std::uint64_t> corruptions{0};
     std::atomic<std::uint64_t> crossThreadFrees{0};
     std::atomic<int> ready{0};
 
     auto worker = [&](int threadIndex) {
-        std::mt19937 rng(1000u + static_cast<std::uint32_t>(threadIndex));
+        std::mt19937 rng(options.seed + static_cast<std::uint32_t>(threadIndex));
         std::vector<Block> live;
 
         auto release = [&](const Block& block) {
             if (!CheckPattern(block.ptr, block.size, block.seed))
             {
                 corruptions.fetch_add(1, std::memory_order_relaxed);
@@ -146,7 +150,34 @@ StressResult RunMultiThreadStress(A& allocator, const StressOptions& options = {
         allocator.Deallocate(block.ptr);
     }
 
     return {allocations.load(), failures.load(), corruptions.load(), crossThreadFrees.load()};
 }
 
+//------------------------------------------------------------------------------
+// 繰り返しの回数と乱数の種を、環境変数で変えられるようにする。
+//   GMEM_STRESS_ROUNDS：繰り返す回数（既定 3）。夜間のテストでは大きくする
+//   GMEM_STRESS_SEED：最初の種（既定 1000）。失敗した種を指定して再実行する
+//------------------------------------------------------------------------------
+
+inline std::uint32_t EnvironmentValue(const char* name, std::uint32_t defaultValue)
+{
+    char buffer[32]{};
+    std::size_t length = 0;
+    if (::getenv_s(&length, buffer, sizeof(buffer), name) != 0 || length == 0)
+    {
+        return defaultValue;
+    }
+    return static_cast<std::uint32_t>(std::strtoul(buffer, nullptr, 10));
+}
+
+inline int StressRounds()
+{
+    return static_cast<int>(EnvironmentValue("GMEM_STRESS_ROUNDS", 3));
+}
+
+inline std::uint32_t StressSeed()
+{
+    return EnvironmentValue("GMEM_STRESS_SEED", 1000);
+}
+
 } // namespace gmem::test
```


| 環境変数 | 意味 | 既定値 |
|---|---|---|
| `GMEM_STRESS_ROUNDS` | 種を変えて繰り返す回数 | 3 |
| `GMEM_STRESS_SEED` | 最初の種 | 1000 |

普段のテストでは 3 回だけ繰り返し、すばやく終わるようにします。夜間の自動テストなどでは、回数を大きくして、まれなバグを探します。

```powershell
$env:GMEM_STRESS_ROUNDS = 50
.\Out\bin\x64\Release\Tests.exe --gtest_filter="MultiThreadVerification*"
```

筆者の環境で 50 回（6 種類のアロケータ × 50 個の種 × 8 スレッド × 2 万回の操作）を実行し、すべて通ることを確かめました。合計で約 15 秒でした。

失敗したときは、`SCOPED_TRACE` によって、どの種で失敗したかがメッセージに表示されます。

```text
Google Test trace:
MultiThreadVerificationTests.cpp(行番号): GMEM_STRESS_SEED=1300
```

この種を `GMEM_STRESS_SEED` に指定して、`GMEM_STRESS_ROUNDS=1` で何度も実行すれば、同じ条件を集中的に試せます。GoogleTest の `--gtest_repeat=100` を組み合わせると、同じテストを 100 回繰り返せます。

### プロジェクトへの追加

**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -53,12 +53,13 @@
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="LockFreePoolTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
+    <ClCompile Include="MultiThreadVerificationTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="ThreadCachedPoolTests.cpp" />
     <ClCompile Include="ThreadSafeAllocatorTests.cpp" />
```


## 23.3 AddressSanitizer による検証

[第2章](chapter02.md)で用意した AddressSanitizer で、テスト全体を実行しました。

```powershell
msbuild Allocators.slnx -m -p:Configuration=Debug -p:Platform=x64 -p:GmemAsan=true -t:Rebuild
.\Out\bin\x64\Debug\Tests.exe
```

```text
[==========] 402 tests from 92 test suites ran. (8765 ms total)
[  PASSED  ] 390 tests.
```

AddressSanitizer のエラーは報告されませんでした（スキップされた 12 個は、条件を満たさないアロケータの共通テストです）。

ただし、ここには大きな注意点があります。AddressSanitizer が監視するのは、`malloc` や `new` で確保されたメモリと、スタックやグローバル変数です。**本書のアロケータが `VirtualAlloc` で確保した領域の中は、AddressSanitizer から見ると「全体が使用中の1つの大きなメモリ」**です。アロケータの中でブロックの範囲を超えて書き込んでも、領域の中であれば検出されません。

本書のアロケータのバグを AddressSanitizer で見つけるには、アロケータ自身が「このブロックは解放済み」「この範囲は使っていない」と AddressSanitizer に教える必要があります（手動のポイズニング）。これは[第26章](chapter26.md)で実装します。

## 23.4 Google Benchmark の `->Threads()` による競合測定

### スループットだけでは分からないこと

第18章から第22章では、主に**スループット**（1秒あたりの確保の回数）を測ってきました。しかし、ゲームでは、スループットと同じくらい**1回ごとの時間の分布**が大切です。ロックで守ったアロケータは、平均は速くても、ロックを待つ間に OS に眠らされると、その1回だけ何十マイクロ秒もかかることがあります。

そこで、複数のスレッドで、1回ごとの時間を測るベンチマークを共通ベンチマークに追加しました。

**`Benchmarks/AllocatorBenchmarks.h`**（変更）

```diff
@@ -425,12 +425,60 @@ void BM_MultiThreadFixedSize(benchmark::State& state)
     {
         delete s_env;
         s_env = nullptr;
     }
 }
 
+//------------------------------------------------------------------------------
+// 競合の中での1回ごとの時間（第23章）：各スレッドが 64 バイトの確保と解放の組を繰り返し、
+// 組ごとの時間を rdtsc で測る。各スレッドの p50 / p99 / p99.9 を、全スレッドで平均して報告する
+//------------------------------------------------------------------------------
+
+template <class Env>
+void BM_MultiThreadLatency(benchmark::State& state)
+{
+    static Env* s_env = nullptr;
+    if (state.thread_index() == 0)
+    {
+        s_env = new Env();
+    }
+    const double ticksPerNs = TscTicksPerNanosecond();
+    std::vector<std::uint32_t> ticks;
+    ticks.reserve(1 << 20);
+
+    for (auto _ : state)
+    {
+        auto& allocator = s_env->Get();
+        const std::uint64_t begin = __rdtsc();
+        void* p = allocator.Allocate(64, 16);
+        benchmark::DoNotOptimize(p);
+        allocator.Deallocate(p);
+        const std::uint64_t end = __rdtsc();
+        if (ticks.size() < ticks.capacity())
+        {
+            ticks.push_back(static_cast<std::uint32_t>(std::min<std::uint64_t>(end - begin, UINT32_MAX)));
+        }
+    }
+
+    std::sort(ticks.begin(), ticks.end());
+    auto percentile = [&](double q) {
+        return static_cast<double>(ticks[static_cast<std::size_t>(q * static_cast<double>(ticks.size() - 1))]) /
+               ticksPerNs;
+    };
+    state.counters["p50_ns"] = benchmark::Counter(percentile(0.50), benchmark::Counter::kAvgThreads);
+    state.counters["p99_ns"] = benchmark::Counter(percentile(0.99), benchmark::Counter::kAvgThreads);
+    state.counters["p99.9_ns"] = benchmark::Counter(percentile(0.999), benchmark::Counter::kAvgThreads);
+    state.SetItemsProcessed(state.iterations());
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


各スレッドが 64 バイトの確保と解放の組を繰り返し、組ごとの時間を [第13章](chapter13.md)と同じく `rdtsc` で測ります。各スレッドの中央値（p50）、99 パーセンタイル、99.9 パーセンタイルを求め、`benchmark::Counter::kAvgThreads` で全スレッドの平均として報告します。

**`Benchmarks/MultiThreadComparisonBenchmarks.cpp`**（新規）

```cpp
// 第23章：マルチスレッドのアロケータを、同じ条件で横並びに比べる。
// 64 バイトの確保と解放の組を、1〜8 スレッドで繰り返し、スループットと1回ごとの時間の分布を測る。

#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

struct LockedTlsfEnv
{
    LockedTlsfEnv() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock> allocator;
};

struct ShardedTlsfEnv
{
    static constexpr std::size_t kShards = 8;
    ShardedTlsfEnv()
        : buffers(kShards, std::vector<std::byte>(8_MiB)),
          allocator([this](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); })
    {
    }
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::vector<std::byte>> buffers;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

struct LockFreePoolEnv
{
    LockFreePoolEnv()
        : buffer(64_MiB), metadata(gmem::LockFreePool::MetadataSize(64_MiB / 64)),
          allocator(buffer.data(), buffer.size(), 64, 16, metadata.data(), metadata.size())
    {
    }
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool allocator;
};

struct ThreadCachedPoolEnv
{
    ThreadCachedPoolEnv() : buffer(64_MiB), metadata(gmem::ThreadCachedPool::MetadataSize(64_MiB / 64))
    {
        allocator.emplace(buffer.data(), buffer.size(), 64, 16, metadata.data(), metadata.size());
    }
    auto& Get()
    {
        return *allocator;
    }
    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> allocator;
};

} // namespace

using gmem::bench::BM_MultiThreadLatency;
using gmem::bench::MallocEnv;

#define GMEM_MT_LATENCY(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadLatency, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_MT_LATENCY(MallocEnv);
GMEM_MT_LATENCY(LockedTlsfEnv);
GMEM_MT_LATENCY(ShardedTlsfEnv);
GMEM_MT_LATENCY(LockFreePoolEnv);
GMEM_MT_LATENCY(ThreadCachedPoolEnv);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -51,12 +51,13 @@
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="LockFreePoolBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
+    <ClCompile Include="MultiThreadComparisonBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
     <ClCompile Include="ThreadCachedPoolBenchmarks.cpp" />
     <ClCompile Include="ThreadSafeAllocatorBenchmarks.cpp" />
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_MultiThreadLatency" --benchmark_min_time=0.3s
```

**スループット**（全スレッドの合計、M/s）

| 環境 | 1 | 2 | 4 | 8 スレッド |
|---|---|---|---|---|
| `malloc` | 22.2 | 33.7 | 37.7 | 39.5 |
| ロックで守った TLSF | 19.8 | 17.4 | 14.0 | 14.8 |
| シャーディングした TLSF | 18.8 | 16.4 | 39.3 | 34.7 |
| ロックフリープール | 35.3 | 35.8 | 35.3 | 32.2 |
| スレッドローカルキャッシュ | 51.2 | 101.9 | 146.7 | 166.8 |

**99.9 パーセンタイル**（1000 回に 1 回の遅い操作の時間）

| 環境 | 1 | 2 | 4 | 8 スレッド |
|---|---|---|---|---|
| `malloc` | 53 ns | 72 ns | 317 ns | 1,095 ns |
| ロックで守った TLSF | 60 ns | 10,360 ns | 25,517 ns | **47,825 ns** |
| シャーディングした TLSF | 59 ns | 11,114 ns | 247 ns | 2,533 ns |
| ロックフリープール | 39 ns | 120 ns | 151 ns | 189 ns |
| スレッドローカルキャッシュ | 20 ns | 22 ns | 23 ns | **23 ns** |

（この測定では、1回ごとに `rdtsc` を読むので、スループットは他の章のベンチマークより低めに出ます。）

## 23.5 結果の読み方：スループット、レイテンシ、スケーラビリティ

**ロックの裾は極端に長い。** ロックで守った TLSF の 99.9 パーセンタイルは、2 スレッドで 10µs、8 スレッドで 48µs でした。中央値（約 44ns）の 1000 倍です。SRW ロックは、しばらく回っても取れなければ、スレッドを OS に眠らせます。眠ったスレッドは、ロックが空いてもすぐには起きられず、OS のスケジューラの都合で数十マイクロ秒待たされることがあります。1フレームに1万回の確保があれば、99.9 パーセンタイルの遅さは毎フレーム 10 回起き、合計で 0.5ms 近くになりえます。

**シャーディングは、シャードが重なると効かない。** シャーディングした TLSF は、4 スレッドではよくスケールしましたが、2 スレッドではロックで守った TLSF と同じく遅く、裾も長くなりました。スレッドへのシャードの割り当ては、スレッドが初めて使った順の番号で決めているので、ベンチマークのスレッドの作られ方によっては、2 つのスレッドが同じシャードになることがあります。シャーディングの効果は、スレッドとシャードの対応に依存するのです。

**ロックフリーは裾が短い。** ロックフリープールは、スループットは横ばいでしたが、8 スレッドでも 99.9 パーセンタイルは 189ns でした。ロックフリーのコードは、誰も眠らされないので、最悪の場合の時間が予測しやすいのです。これは、ロックフリーの本当の利点です。

**スレッドローカルキャッシュは、すべての面で最良。** スループットはスレッドの数に応じて伸び、99.9 パーセンタイルはスレッドの数によらず約 23ns でした。ほとんどの操作が手元の在庫だけで終わり、他のスレッドの影響を受けないからです。

マルチスレッドのアロケータを評価するときは、次の3つを必ず見ます。

| 観点 | 測るもの | 本章の結果で分かったこと |
|---|---|---|
| スループット | 1秒あたりの回数（全スレッドの合計） | ロックとロックフリーは横ばい、スレッドごとに分けた方法だけが伸びる |
| レイテンシ | 1回ごとの時間の分布（p99、p99.9） | ロックは平均が良くても裾が極端に長い |
| スケーラビリティ | スレッドの数を変えたときの変化 | 2 スレッドと 4 スレッドで傾向が変わることもある。数点で測る |

## まとめ

- マルチスレッドのストレステストには、ランダムな操作、壊れたことを検出する模様、同時に動く時間を長くする工夫が必要。最後にアロケータの内部の状態も確かめる
- 第3部のすべてのアロケータを、同じストレステストで横並びに検証した
- 結果は再現しないが、種を変えて何度も繰り返し、失敗した種を表示する。環境変数で回数と種を変えられるようにした
- AddressSanitizer で全テストが通った。ただし、アロケータの領域の中は監視されない（第26章で手動のポイズニングを入れる）
- ロックで守ったアロケータは、99.9 パーセンタイルが 8 スレッドで約 48µs と極端に長かった。スレッドローカルキャッシュはスレッドの数によらず約 23ns だった
