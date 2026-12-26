# 第29章 総合ベンチマークと比較評価

[← 前章：ゲームエンジンへの組み込み](chapter28.md) ｜ [目次へ戻る](README.md) ｜ [付録A：C++23 機能早見表 →](appendixA.md)

最後の章では、本書で作ったすべてのアロケータを、同じ条件でもう一度測り直し、並べて比べます。

各章のベンチマークは、その章を書いた時点で測ったものです。[第13章](chapter13.md)で、ハイブリッドな CPU（P コアと E コア）のせいで結果がばらつくことに気づき、ベンチマークを P コアに固定するようにしました。それより前の章の数字は、固定する前のものです。本章では、すべてを P コアに固定した状態で、1 回の実行でまとめて測りました。

## 測定の条件

| 項目 | 内容 |
|---|---|
| CPU | Intel Core i9-12900K（P コア 8 個 / 16 スレッド、E コア 8 個）。ベンチマークは P コアに固定 |
| OS | Windows 11 Pro |
| コンパイラ | MSVC v145（Visual Studio 2026）、`/std:c++23preview`、Release（`/O2`） |
| 方法 | Google Benchmark。各ベンチマークを 3 回繰り返し、平均を使う |
| 実行 | `Benchmarks.exe --benchmark_repetitions=3 --benchmark_report_aggregates_only=true --benchmark_out=all.json` |

全部で 300 以上のベンチマークがあり、3 回ずつの繰り返しを含めて、1 回の実行に約 10 分かかりました。測定中は、ほかの重い処理（ビルドなど）を止めています。

## 29.1 全アロケータの性能比較（確保・解放・混在パターン）

### 確保と解放の速さ

[第6章](chapter06.md)の共通のベンチマークの結果です。時間は、確保と解放の組 1 回あたり（ns）です。

| アロケータ | 確保と解放<br>（64 B） | 1000 個<br>LIFO | 1000 個<br>FIFO | ゲームを模した<br>確保の列（µs） | 章 |
|---|---|---|---|---|---|
| リニア | 1.4 | 0.9 | 0.9 | 323 | 7 |
| プール | 2.3 | 3.0 | 4.4 | ― | 11 |
| ダブルバッファ（フレーム） | 2.7 | ― | ― | ― | 10 |
| ダブルエンドスタック（上 / 下） | 3.8 / 4.4 | 4.3 / 5.0 | ― | ― | 9 |
| スタック | 4.0 | 4.8 | ― | ― | 8 |
| サイズクラス | 4.2 | 4.3 | 4.9 | 749 | 15 |
| フリーリスト（First-Fit） | 9.3 | 7.8 | 9.5 | 1,686 | 12 |
| フリーリスト（Next-Fit） | 9.7 | 8.0 | 9.5 | 2,728 | 12 |
| フリーリスト（Best-Fit） | 9.4 | 8.0 | 9.3 | 9,738 | 12 |
| バディ | 177.5 | 11.9 | 11.7 | 1,091 | 14 |
| TLSF | 13.4 | 13.2 | 13.0 | 1,626 | 13 |
| `malloc` / `free`（基準） | 22.4 | 25.1 | 25.3 | 2,805 | 6 |
| `DebugAllocator<TLSF>` | 26.8 | 27.8 | 27.7 | 4,214 | 26 |
| `TrackedAllocator<TLSF>`（Release） | 13.7 | 13.2 | 13.2 | 1,610 | 27 |

― は、そのアロケータの性質上、測れない（または意味がない）組み合わせです。リニアやスタックは FIFO の順番で解放できず、プールは大きさのばらばらな確保の列を扱えません。

読み取れることをまとめます。

- **専用のアロケータは、`malloc` の 5〜25 倍速い**。リニアは 1 回 1ns 前後で、ほぼメモリへの書き込みの速さです。プール、スタック、サイズクラスも 2〜5ns に収まります
- **汎用のアロケータどうしの差は小さい**。First-Fit、TLSF、`malloc` は 9〜25ns の範囲です。単純な確保と解放の繰り返しでは、空きブロックの探索がほとんど起きないからです
- **差が出るのは、ゲームを模した確保の列**。大きさも寿命もばらばらな 10 万回の操作では、Best-Fit が 9.7ms と最も遅く（空きブロックを全部調べるため）、サイズクラスが 0.75ms と最も速くなりました。TLSF は First-Fit とほぼ同じ速さですが、次の節で見るとおり、最悪の時間と断片化で差がつきます
- **バディの「確保と解放（64 B）」が 177ns と遅い**のは、このベンチマークの特殊な条件のせいです。空の 64MB のヒープから 64 バイトを確保すると、最大のブロックから 20 段の分割が起き、解放するとまた 20 段の結合が起きます。1000 個をまとめて確保する LIFO では、分割した残りを使い回すので 11.9ns に下がります
- **計測のラッパは、無効にすればコストは 0**。Release の `TrackedAllocator<TLSF>` は、素の TLSF と誤差の範囲で同じです

### 最悪の時間（レイテンシ）

ゲームでは、平均よりも**最悪の場合**が大事です。1 フレームに 1 回でも 100µs かかる確保があれば、フレームの予算（16.6ms）の 0.6% を一瞬で使ってしまいます。ゲームを模した確保の列の、1 回ごとの時間の分布です（[第13章](chapter13.md)の `BM_TraceLatency`）。

| アロケータ | p99 | p99.9 | 最大 |
|---|---|---|---|
| バディ | 35 ns | 55 ns | 90 µs |
| サイズクラス | 46 ns | 69 ns | 60 µs |
| TLSF | 49 ns | 88 ns | 91 µs |
| First-Fit | 58 ns | 469 ns | 70 µs |
| `malloc` | 162 ns | 369 ns | 122 µs |
| Best-Fit | 778 ns | 917 ns | 95 µs |

- **p99.9 では、TLSF は First-Fit の約 5 分の 1**。First-Fit は、空きブロックの一覧の前のほうが細切れになると、探索が長くなる確保が出てきます。TLSF とバディとサイズクラスは、空きの探し方が O(1) なので、p99.9 でも 100ns を切ります
- **最大の値は、どのアロケータも 60〜120µs**。これはアロケータのせいではなく、OS の割り込みやスレッドの切り替えが、たまたま計測の途中に入ったものです。10 万回の計測では、ほぼ必ず 1 回は起きます。アロケータの性質を見るには、p99.9 までを見ます

### メモリの局所性

アロケータの選び方は、確保の速さだけでなく、**確保したデータをたどる速さ**にも影響します。20 万個のノードの連結リストを、確保した順につないでたどった時間です（[第7章](chapter07.md)の `BM_ListTraversal`）。

| アロケータ | 時間 | `malloc` に対して |
|---|---|---|
| リニア | 415 µs | 3.4 倍速い |
| サイズクラス | 429 µs | 3.3 倍速い |
| プール | 461 µs | 3.1 倍速い |
| TLSF | 499 µs | 2.8 倍速い |
| `malloc` | 1,412 µs | ― |

本書のアロケータは、続けて確保したブロックを隣り合わせに置くので、たどるときにキャッシュとプリフェッチが効きます。`malloc` は、ブロックの前に管理情報を置き、ほかの確保のブロックも間に入るので、同じ数のノードでもキャッシュラインを多く使います。

### ゲームらしい場面

| 場面 | 本書のアロケータ | `malloc` / `new` | 倍率 | 章 |
|---|---|---|---|---|
| 1 フレームの一時データ（1 万回の確保） | 21 µs（リニア） | 473 µs | 22 倍 | 7 |
| ダブルバッファのフレーム | 60 µs | 416 µs | 7 倍 | 10 |
| アセットのロード（ダブルエンドスタック） | 1.9 µs | 49 µs | 25 倍 | 9 |
| オブジェクト 1000 個の生成と破棄 | 3.5 µs（`ScopeStack`）<br>13.6 µs（`New` + TLSF） | 25.0 µs | 7 倍 / 1.8 倍 | 25 |

いちばん差が大きいのは、「まとめて捨てられるデータ」をまとめて扱う場面です。個別の解放をやめるだけで、20 倍以上速くなります。

## 29.2 断片化耐性の比較（長時間シミュレーション）

各章のベンチマークは、長くても 10 万回の操作でした。断片化は、ゲームを何時間も遊んだ後に表に出る問題です。そこで、より長く、寿命の違う確保が混ざった操作の列で、アロケータを比べます。

**`Benchmarks/FragmentationBenchmarks.cpp`**（新規）

```cpp
// 第29章 断片化耐性の比較（長時間シミュレーション）
//   寿命の違う確保（短い・中くらい・レベルの間ずっと）が混ざった 200 万回の操作を、同じ容量（32MB）の
//   アロケータで流し、ときどき「今、確保できる最大の大きさ」を調べて、断片化の進み方を比べる。
//   環境変数 GMEM_FRAG_CSV にファイル名を指定すると、時系列を CSV で書き出す。

#include "AllocationTrace.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <queue>
#include <random>
#include <string>
#include <vector>

using namespace gmem::literals;

namespace {

using gmem::bench::AllocationOp;

constexpr std::size_t kCapacity = 32_MiB; // バディアロケータに合わせて 2 のべき乗にする
constexpr std::size_t kEvents = 2'000'000;
constexpr std::size_t kLevelPeriod = 250'000; // この操作の数ごとに「レベルが切り替わる」
constexpr std::size_t kProbeInterval = 50'000;

//------------------------------------------------------------------------------
// 長時間のトレース
//   70.0%：短い寿命（1〜200 操作後に解放。一時的なバッファ）
//   29.2%：中くらいの寿命（500〜10,000 操作。エンティティ、コンポーネント）
//    0.8%：レベルの寿命（次のレベルの切り替えまで。半分は 4〜32KB の大きめのもの）
//   生きているバイト数のピークは、容量（32MB）の約 6 割になる
//------------------------------------------------------------------------------

struct LongRunTrace
{
    std::vector<AllocationOp> ops;
    std::uint32_t slotCount = 0;
    std::size_t peakLiveBytes = 0;
};

const LongRunTrace& GetLongRunTrace()
{
    static const LongRunTrace trace = [] {
        LongRunTrace result;
        std::mt19937 rng(2029);
        auto between = [&rng](std::uint64_t low, std::uint64_t high) {
            return std::uniform_int_distribution<std::uint64_t>(low, high)(rng);
        };

        struct Death
        {
            std::uint64_t time;
            std::uint32_t slot;
            bool operator>(const Death& other) const noexcept { return time > other.time; }
        };
        std::priority_queue<Death, std::vector<Death>, std::greater<>> deaths;
        std::vector<std::uint32_t> freeSlots;
        std::vector<std::uint32_t> sizes;
        std::size_t live = 0;

        for (std::uint64_t t = 0; result.ops.size() < kEvents; ++t)
        {
            // 寿命が尽きたものを解放する
            while (!deaths.empty() && deaths.top().time <= t)
            {
                const std::uint32_t slot = deaths.top().slot;
                deaths.pop();
                result.ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
                live -= sizes[slot];
                freeSlots.push_back(slot);
            }

            std::uint32_t slot = 0;
            if (freeSlots.empty())
            {
                slot = result.slotCount++;
                sizes.push_back(0);
            }
            else
            {
                slot = freeSlots.back();
                freeSlots.pop_back();
            }

            const auto kind = between(0, 999);
            std::uint32_t size = 0;
            std::uint64_t death = 0;
            if (kind < 700)
            {
                size = gmem::bench::SampleGameLikeSize(rng);
                death = t + between(1, 200);
            }
            else if (kind < 992)
            {
                size = gmem::bench::SampleGameLikeSize(rng);
                death = t + between(500, 10'000);
            }
            else
            {
                size = between(0, 1) == 0 ? gmem::bench::SampleGameLikeSize(rng)
                                          : static_cast<std::uint32_t>(between(4_KiB, 32_KiB));
                death = (t / kLevelPeriod + 1) * kLevelPeriod; // 次のレベルの切り替えで、まとめて解放
            }
            sizes[slot] = size;
            live += size;
            result.peakLiveBytes = std::max(result.peakLiveBytes, live);
            deaths.push({death, slot});
            result.ops.push_back({AllocationOp::Kind::Allocate, slot, size});
        }
        while (!deaths.empty())
        {
            result.ops.push_back({AllocationOp::Kind::Deallocate, deaths.top().slot, 0});
            deaths.pop();
        }
        return result;
    }();
    return trace;
}

//------------------------------------------------------------------------------
// アロケータごとの操作
//------------------------------------------------------------------------------

// Allocate / Deallocate を持つ普通のアロケータ
template <class Heap>
class PointerHeapOps
{
public:
    explicit PointerHeapOps(Heap& heap, std::size_t slots) : m_heap(heap), m_ptrs(slots, nullptr) {}

    bool Allocate(std::uint32_t slot, std::size_t size) noexcept
    {
        m_ptrs[slot] = m_heap.Allocate(size, 16);
        return m_ptrs[slot] != nullptr;
    }

    void Deallocate(std::uint32_t slot) noexcept
    {
        m_heap.Deallocate(m_ptrs[slot]);
        m_ptrs[slot] = nullptr;
    }

    void Tick(std::size_t) noexcept {}

    // 今、確保できる最大の大きさを、二分探索で調べる（確保して、すぐ解放する）
    std::size_t LargestAllocatable() noexcept
    {
        std::size_t low = 0;
        std::size_t high = kCapacity;
        while (high - low > 4_KiB)
        {
            const std::size_t mid = low + (high - low) / 2;
            if (void* p = m_heap.Allocate(mid, 16))
            {
                m_heap.Deallocate(p);
                low = mid;
            }
            else
            {
                high = mid;
            }
        }
        return low;
    }

    std::uint64_t FullDefrags() const noexcept { return 0; }

private:
    Heap& m_heap;
    std::vector<void*> m_ptrs;
};

// 再配置可能ヒープ：ハンドルで参照し、少しずつ詰め直す。末尾に空きがなければ全体を詰め直す
class RelocatableOps
{
public:
    RelocatableOps(gmem::RelocatableHeap& heap, std::size_t slots) : m_heap(heap), m_handles(slots) {}

    bool Allocate(std::uint32_t slot, std::size_t size) noexcept
    {
        gmem::HeapHandle handle = m_heap.Allocate(size);
        if (handle.IsNull() && m_heap.DeadBytes() >= size)
        {
            m_heap.DefragmentAll();
            ++m_fullDefrags;
            handle = m_heap.Allocate(size);
        }
        m_handles[slot] = handle;
        return !handle.IsNull();
    }

    void Deallocate(std::uint32_t slot) noexcept
    {
        m_heap.Free(m_handles[slot]);
        m_handles[slot] = {};
    }

    // 256 操作ごとに、最大 256KB だけ詰め直す（ゲームなら 1 フレームに 1 回）
    void Tick(std::size_t event) noexcept
    {
        if (event % 256 == 0)
        {
            (void)m_heap.Defragment(256_KiB);
        }
    }

    // 確保は常に末尾から切り出すので、末尾の空きが確保できる最大の大きさ
    std::size_t LargestAllocatable() const noexcept
    {
        return m_heap.Capacity() - m_heap.UsedBytes();
    }

    std::uint64_t FullDefrags() const noexcept { return m_fullDefrags; }

private:
    gmem::RelocatableHeap& m_heap;
    std::vector<gmem::HeapHandle> m_handles;
    std::uint64_t m_fullDefrags = 0;
};

//------------------------------------------------------------------------------
// 流して、数える
//------------------------------------------------------------------------------

std::FILE* OpenCsv()
{
    std::size_t length = 0;
    char path[260]{};
    if (::getenv_s(&length, path, sizeof(path), "GMEM_FRAG_CSV") != 0 || length == 0)
    {
        return nullptr;
    }
    std::FILE* file = nullptr;
    return fopen_s(&file, path, "a") == 0 ? file : nullptr;
}

template <class Ops>
void RunLongRun(benchmark::State& state, Ops& ops, const char* name)
{
    const LongRunTrace& trace = GetLongRunTrace();
    std::vector<std::uint32_t> liveSize(trace.slotCount, 0);
    std::FILE* csv = OpenCsv();

    std::uint64_t failures = 0;
    double largestSum = 0.0;
    std::size_t largestMin = kCapacity;
    double fragmentationSum = 0.0;
    std::size_t samples = 0;

    for (auto _ : state)
    {
        std::size_t live = 0;
        std::size_t event = 0;
        for (const AllocationOp& op : trace.ops)
        {
            if (op.kind == AllocationOp::Kind::Allocate)
            {
                if (ops.Allocate(op.slot, op.size))
                {
                    liveSize[op.slot] = op.size;
                    live += op.size;
                }
                else
                {
                    ++failures; // 入らなかった。実際のゲームなら、何かをあきらめる
                }
            }
            else
            {
                ops.Deallocate(op.slot);
                live -= liveSize[op.slot];
                liveSize[op.slot] = 0;
            }
            ops.Tick(event);

            if (++event % kProbeInterval == 0)
            {
                state.PauseTiming();
                const std::size_t largest = ops.LargestAllocatable();
                largestSum += static_cast<double>(largest);
                largestMin = std::min(largestMin, largest);
                // 外部断片化：空いているはずの量（容量 − 生きているバイト数）のうち、1 つの塊として使えない割合
                const double freeBytes = static_cast<double>(kCapacity - live);
                fragmentationSum += 1.0 - std::min(1.0, static_cast<double>(largest) / freeBytes);
                ++samples;
                if (csv != nullptr)
                {
                    std::fprintf(csv, "%s,%zu,%.3f,%.3f\n", name, event, static_cast<double>(largest) / (1 << 20),
                                 static_cast<double>(live) / (1 << 20));
                }
                state.ResumeTiming();
            }
        }
    }
    if (csv != nullptr)
    {
        std::fclose(csv);
    }

    const double n = samples == 0 ? 1.0 : static_cast<double>(samples);
    state.counters["failures"] = static_cast<double>(failures);
    state.counters["largest_avg_MB"] = largestSum / n / (1 << 20);
    state.counters["largest_min_MB"] = static_cast<double>(largestMin) / (1 << 20);
    state.counters["frag_avg"] = fragmentationSum / n;
    state.counters["peak_live_MB"] = static_cast<double>(trace.peakLiveBytes) / (1 << 20);
    state.counters["full_defrags"] = static_cast<double>(ops.FullDefrags());
}

// 同じ容量のバッファを用意する（calloc は 0 で埋めるので、ページに触れる）。
// static な std::vector<std::byte>(kCapacity) や std::make_unique<std::byte[]>(kCapacity) と書くと、
// C++20/23 ではどちらも constexpr なので、MSVC はコンパイル時の定数初期化を試みて 32MB の配列を評価し、
// コンパイラのヒープを使い果たす（C1060）。constexpr でない calloc で、実行時に確保する
std::byte* Buffer()
{
    static std::byte* buffer = static_cast<std::byte*>(std::calloc(kCapacity, 1)); // プロセスの終わりまで使う
    return buffer;
}

template <gmem::FitPolicy Policy>
void BM_LongRun_FreeList(benchmark::State& state, const char* name)
{
    gmem::FreeListAllocator heap(Buffer(), kCapacity, Policy);
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, name);
}

void BM_LongRun_FirstFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::FirstFit>(state, "FirstFit");
}

void BM_LongRun_NextFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::NextFit>(state, "NextFit");
}

void BM_LongRun_BestFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::BestFit>(state, "BestFit");
}

void BM_LongRun_Tlsf(benchmark::State& state)
{
    gmem::TlsfAllocator heap(Buffer(), kCapacity);
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "TLSF");
}

void BM_LongRun_Buddy(benchmark::State& state)
{
    std::vector<std::byte> metadata(gmem::BuddyAllocator::MetadataSize(kCapacity, 64));
    gmem::BuddyHeap heap(Buffer(), kCapacity, 64, metadata.data(), metadata.size());
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "Buddy");
}

void BM_LongRun_SizeClass(benchmark::State& state)
{
    // 小さな確保のスラブに 8MB、大きな確保の TLSF に 24MB（合計は同じ 32MB）
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    auto* small = *arena.CreateRegion({.name = "Small", .size = 8_MiB, .prefault = true});
    auto* large = *arena.CreateRegion({.name = "Large", .size = 24_MiB, .prefault = true});
    std::optional<gmem::SizeClassAllocator> heap;
    heap.emplace(*small, *large);
    PointerHeapOps ops(*heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "SizeClass");
}

void BM_LongRun_Relocatable(benchmark::State& state)
{
    // ハンドルの表もバッファの中に置くので、ヒープとして使える量は少し減る
    gmem::RelocatableHeap heap(Buffer(), kCapacity, GetLongRunTrace().slotCount);
    RelocatableOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "Relocatable");
}

} // namespace

BENCHMARK(BM_LongRun_FirstFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_NextFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_BestFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Tlsf)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Buddy)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_SizeClass)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Relocatable)->Unit(benchmark::kMillisecond)->Iterations(1);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -43,12 +43,13 @@
   <ItemGroup>
     <ClCompile Include="AtomicLinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
     <ClCompile Include="DebugAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="FragmentationBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="JobAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
```


> **はまった話**　最初、32MB のバッファを `static std::vector<std::byte> buffer(kCapacity);` と書いたところ、コンパイラが「ヒープの領域を使い果たしました」（C1060）で止まりました。C++20 から `std::vector` は `constexpr` で使えるので、MSVC は `static` 変数を**コンパイル時に**初期化しようとし、32MB の配列をコンパイラの中で評価しようとしたのです。`std::make_unique<std::byte[]>` に変えても、C++23 では `std::unique_ptr` も `constexpr` なので同じでした。`constexpr` でない `std::calloc` で、実行時に確保して解決しています。大きな `static` のバッファを置くときは、気をつけてください。

### シミュレーションの設計

操作の列は、次の 3 種類の確保を混ぜて作ります。

| 種類 | 割合 | 寿命 | 大きさ | ゲームでの例 |
|---|---|---|---|---|
| 短い | 70% | 1〜200 操作 | ゲームらしい分布（第13章） | 一時的なバッファ、文字列 |
| 中くらい | 29.2% | 500〜10,000 操作 | ゲームらしい分布 | エンティティ、コンポーネント、AI の状態 |
| レベル | 0.8% | 次のレベルの切り替えまで | 半分は 4〜32KB | レベルのデータ、ナビメッシュ |

全部で約 200 万回の操作（確保と解放の合計）で、レベルは約 50 万回の操作ごとに切り替わります。生きているバイト数のピークは 20.3MB で、すべてのアロケータに同じ 32MB の容量を与えました（ピークの約 1.6 倍）。

5 万回の操作ごとに、「今、確保できる最大の大きさ」を調べます。確保を試して、成功したら解放する二分探索です。この値と「容量 − 生きているバイト数」を比べると、空きのうちどれだけが 1 つの塊として使えるか（外部断片化）が分かります。

公平に比べるための注意がいくつかあります。

- バディの容量は 2 のべき乗でなければならないので、容量を 32MB にそろえました
- サイズクラスは、小さな確保のスラブに 8MB、大きな確保の TLSF に 24MB を割り当てました。確保できる最大の大きさは、大きな確保の側（最大 24MB）で決まります
- 再配置可能ヒープは、ハンドルの表をバッファの中に置くので、ヒープとして使える量が少し減ります。256 操作ごとに最大 256KB だけ詰め直します（ゲームなら 1 フレームに 1 回）
- 時間には、二分探索の時間を含めていません

### 結果

```powershell
$env:GMEM_FRAG_CSV = "frag.csv"
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter=LongRun
```

| アロケータ | 確保の失敗 | 確保できる最大の<br>大きさ（平均） | 同（最小） | 外部断片化<br>（平均） | 時間 |
|---|---|---|---|---|---|
| 再配置可能ヒープ | 0 | 22.0 MB | 13.7 MB | 0.03 | 115 ms |
| Best-Fit | 0 | 15.2 MB | 11.1 MB | 0.30 | 251 ms |
| TLSF | 0 | 14.8 MB | 10.5 MB | 0.32 | 30 ms |
| Next-Fit | 0 | 11.2 MB | 7.0 MB | 0.49 | 39 ms |
| サイズクラス | 0 | 7.9 MB | 3.6 MB | 0.64 | 15 ms |
| バディ | 0 | 7.0 MB | 4.0 MB | 0.68 | 20 ms |
| First-Fit | **25** | 4.6 MB | **0.4 MB** | **0.81** | 41 ms |

時間の経過とともに、確保できる最大の大きさがどう変わったかを、グラフにしました。点線は「容量 − 生きているバイト数」で、断片化がなければ、この線まで確保できるはずです。

![長時間シミュレーションでの、確保できる最大の大きさの推移](images/ch29_fragmentation.png)

### 考察

**First-Fit は、時間とともに確実に悪くなる。** 確保できる最大の大きさは、最初の 26MB から、最後には 1MB 前後まで落ちました。最小は 0.4MB で、空きの合計は 10MB 以上あるのに、512KB の確保もできない瞬間がありました。その結果、ピークの 1.6 倍の容量があるにもかかわらず、25 回の確保に失敗しています。First-Fit は先頭から最初に入る穴を使うので、先頭のあたりに長寿命のブロックと小さな穴が混ざっていき、大きな空きを少しずつ削っていくからです。

**TLSF と Best-Fit は、レベルが切り替わっても 10MB 以上を保つ。** グラフを見ると、最初のレベルの切り替え（50 万回の操作）の後、TLSF と Best-Fit は約 13MB で横ばいになり、それ以上は悪くなりません。大きさの近い穴を選ぶので、穴が無駄に削られないからです。ただし、Best-Fit は空きブロックを全部調べるので、TLSF の 8 倍遅くなりました。**TLSF は、Best-Fit とほぼ同じ断片化耐性を、First-Fit 並みの速さで実現している**ことが、長時間のシミュレーションで確かめられました。

**それでも、レベルの切り替えで空きは元に戻らない。** 点線（空きの合計）は、レベルの切り替えのたびに 31MB まで回復しています。レベルのデータがまとめて解放されるからです。しかし、TLSF と Best-Fit の「確保できる最大の大きさ」は 13MB のままです。中くらいの寿命のブロックが、領域のあちこちに散らばって残っているからです。**寿命の違うデータを同じヒープに混ぜると、長寿命のデータが「杭」になって、空きを分断し続ける**。第28章で、レベルのデータをスタックに分けたのは、このためです。

**再配置可能ヒープだけが、空きを完全に取り戻す。** グラフの桃色の線は、ほぼ点線に重なっています。少しずつ詰め直すことで、空きが常に末尾に集まるからです。外部断片化は平均 0.03 で、ほぼ 0 です。そのかわり、ハンドルを通したアクセス（[第16章](chapter16.md)では、ポインタの約 4 倍の時間）と、詰め直しのコピーのコストを払います。

**バディとサイズクラスは、別の理由で小さい。** バディは、ブロックの大きさが 2 のべき乗なので、確保できる最大の大きさも 2 のべき乗（16MB、8MB、4MB）の段階でしか変わりません。内部断片化（平均 25%、[第14章](chapter14.md)）も加わります。サイズクラスは、大きな確保を 24MB の TLSF に任せているので、そもそも上限が低く、さらに小さな確保のスラブが空いても大きな確保には使えません。どちらも、「大きな塊を確保できるか」という尺度では不利ですが、それぞれの得意な用途（GPU のメモリの管理、小さなオブジェクトの大量の確保）では問題になりません。

> **実務の話**　ゲームの終盤のバグで最も厄介なのは、「12 時間遊ぶと、ロードでクラッシュする」というものです。原因の多くは、本節で見たような断片化です。開発の早い段階で、本節のような長時間のシミュレーションを、**実際のゲームの確保の記録**（第27章のトラッキングで記録したもの）で回せるようにしておくと、アロケータの選択や、データの置き場所の変更の効果を、数分で確かめられます。

## 29.3 シングルスレッド vs マルチスレッドの比較

### 大きさのばらばらな確保（汎用ヒープ）

複数のスレッドが、それぞれ確保と解放を繰り返したときの、全スレッドの合計の処理量です（百万回 / 秒。[第18章](chapter18.md)の `BM_MultiThreadAllocFree`）。

| アロケータ | 1 スレッド | 2 | 4 | 8 |
|---|---|---|---|---|
| TLSF + SRW ロック | 31.4 | 29.6 | 22.1 | 13.3 |
| TLSF + `std::mutex` | 28.6 | 26.6 | 20.3 | 12.4 |
| TLSF + スピンロック | 32.6 | 23.0 | 16.9 | 11.6 |
| サイズクラス + ロック | 42.0 | 37.5 | 32.7 | 16.1 |
| `malloc` | 28.0 | 38.1 | 61.9 | 78.4 |
| **シャーディングした TLSF** | 29.2 | 48.4 | 102.0 | **169.1** |

### 同じ大きさの確保（プール）

| アロケータ | 1 スレッド | 2 | 4 | 8 |
|---|---|---|---|---|
| プール + スピンロック | 46.6 | 24.8 | 19.9 | 15.8 |
| プール + SRW ロック | 47.1 | 43.3 | 34.7 | 18.6 |
| ロックフリープール | 65.4 | 68.2 | 74.9 | 73.0 |
| `malloc` | 34.7 | 49.2 | 104.6 | 116.2 |
| **スレッドキャッシュ付きプール** | 228.0 | 395.1 | 535.3 | **533.1** |

### 1 フレームの一時データ（リニアアロケータ）

ワーカーが 1 フレームの中で一時データを確保する場面です（[第19章](chapter19.md)の `BM_ParallelFrame`）。

| 方法 | 1 ワーカー | 2 | 4 | 8 |
|---|---|---|---|---|
| リニア + スピンロック | 78.8 | 39.8 | 26.5 | 20.1 |
| リニア + SRW ロック | 80.6 | 70.4 | 57.6 | 41.1 |
| アトミックなリニア（`fetch_add`） | 151.3 | 55.7 | 43.6 | 36.7 |
| `malloc` | 39.1 | 66.7 | 111.5 | 152.6 |
| **アトミックなリニア + ワーカーごとのバッファ** | 289.1 | 489.1 | 875.1 | **927.4** |

### 最悪の時間（8 スレッド）

| アロケータ | p50 | p99 | p99.9 |
|---|---|---|---|
| TLSF + ロック | 44 ns | 12,489 ns | 96,113 ns |
| シャーディングした TLSF | 157 ns | 1,135 ns | 2,278 ns |
| `malloc` | 194 ns | 897 ns | 1,375 ns |
| ロックフリープール | 22 ns | 141 ns | 192 ns |
| スレッドキャッシュ付きプール | 9 ns | 10 ns | 334 ns |

### 考察

**1 つのロックで守ったアロケータは、スレッドが増えるほど遅くなる。** TLSF + ロックは、8 スレッドで 1 スレッドの半分以下の処理量になりました。最悪の時間はさらに深刻で、p99.9 が 96µs です。ロックを待つスレッドが眠り、起こされるまでに時間がかかるからです。ロックの種類（SRW、`std::mutex`、スピンロック）による差は、競合が激しいと小さくなり、スピンロックがいちばん悪くなります。

**`malloc` は、意外にスケールする。** Windows のヒープ（低断片化ヒープ）は、小さな確保の競合を減らす仕組みを内部に持っているので、8 スレッドで 78M/s まで伸びます。「自前のアロケータにロックを付けただけ」のものより、マルチスレッドでは速いのです。自前のアロケータをマルチスレッドで使うなら、ロックを付けるだけでは不十分だということが分かります。

**共有するものを減らすと、桁が変わる。** シャーディング（第18章）で 169M/s、スレッドキャッシュ（第21章）で 533M/s、ワーカーごとのバッファ（第19章、第22章）で 927M/s です。どれも、「ほとんどの確保で、ほかのスレッドと共有するデータに触らない」ようにした結果です。ロックフリー（第20章）は、ロックを無くしても共有する先頭が 1 つなので、73M/s で頭打ちでした。

**最悪の時間は、スレッドごとの構造で劇的に良くなる。** スレッドキャッシュ付きプールは、8 スレッドでも p99 が 10ns で、1 スレッドのときと変わりません。ゲームのフレームの時間を安定させるには、平均の処理量よりも、この性質が重要です。

### シングルスレッドとマルチスレッドの使い分け

| 状況 | 選ぶもの | 理由 |
|---|---|---|
| 1 つのスレッドだけが使う | ロックなしのアロケータ（`NullLock`） | ロックの 10ns 前後のコストも払わない |
| たまに複数のスレッドが使う（ロード中など） | ロック付き（SRW） | 競合がなければ速い。実装が簡単 |
| ジョブの中の一時データ | ワーカーごとのフレームアロケータ | 共有しないので、ロックもアトミックな操作もいらない |
| 複数のスレッドで、同じ大きさのものを頻繁に | スレッドキャッシュ付きプール | 8 スレッドでも速さと最悪の時間が変わらない |
| 複数のスレッドで、大きさのばらばらなものを頻繁に | シャーディングした TLSF、またはスレッドキャッシュ付きのサイズクラス | 共有の構造に触る回数を減らす |

## 29.4 結果の考察とまとめ

[第1章](chapter01.md)では、汎用のアロケータ（`malloc` / `new`）の弱点として、**実行時間が一定でない**こと、**断片化**、**グローバルロックによるスレッドの競合**、**追跡とデバッグのしにくさ**の 4 つを挙げました。29 章をかけて作ったアロケータが、それぞれにどう答えたかを振り返ります。

### 実行時間（速さと予測できること）

- 用途を絞ったアロケータ（リニア、プール、スタック、サイズクラス）は、`malloc` の 5〜25 倍速い
- 汎用のアロケータ（TLSF）は、`malloc` の約 1.7 倍速い。差は小さいが、最悪の時間は大幅に良い
- マルチスレッドでは、共有するものを減らす設計が決定的で、ワーカーごとのバッファは `malloc` の 6 倍の処理量になった
- 速さの差がいちばん大きいのは、個別の解放をやめて「まとめて捨てる」設計にしたとき（20 倍以上）
- 起動時にメモリを一括で確保し、領域ごとに予算を決めたので、ゲームの最中に OS にメモリを求めることはない（第5章、第28章）
- 本書のアロケータの多くは、確保と解放が O(1) で、p99.9 まで 100ns を切る

### 断片化

- First-Fit は、長時間の実行で確実に悪化し、容量に余裕があっても確保に失敗した
- TLSF は、Best-Fit 並みの断片化耐性を、First-Fit 並みの速さで実現する。本書の汎用ヒープの第一の候補
- それでも、寿命の違うデータを同じヒープに混ぜると、長寿命のデータが空きを分断する。**データを寿命で分けて、別の領域に置く**ことが、どのアロケータの選択よりも効く
- 断片化を完全に防ぐには、再配置（ハンドルとデフラグ）が必要。アクセスのコストと引き換え

### スレッドの競合

- 1 つのロックで守ったアロケータは、8 スレッドで処理量が半分以下になり、最悪の時間は 100µs 近くまで悪化した
- シャーディング、スレッドキャッシュ、ワーカーごとのバッファで共有するものを減らすと、処理量は `malloc` を上回り、最悪の時間は 10ns 台に抑えられる
- ロックフリーは、共有する先頭が 1 つである限りスケールしない。ロックを無くすことより、共有を無くすことが効く

### 追跡とデバッグ

- 予算、使用量、ピーク、タグ、フレームごとの確保回数、メモリマップで、メモリの使い方を数字と絵で見られる（第27章）
- ガードバイト、ガードページ、ASan との連携で、メモリのバグを壊した瞬間に近いところで捕まえられる（第26章）
- これらの道具は、リリースのビルドではコストが 0 になる

### 最後に

アロケータは、ゲームエンジンの中では地味な部品です。うまく動いているときは、誰もその存在を意識しません。しかし、うまく動いていないときは、フレームレートの低下、12 時間後のクラッシュ、再現しないメモリ破壊という、最も解決の難しい問題として現れます。

本書で見てきたとおり、「どのアロケータが一番速いか」に、1 つの答えはありません。データの寿命、大きさ、スレッド、量を見て、それに合ったアロケータを選び、組み合わせ、測って確かめる。その繰り返しが、ゲームのメモリ管理です。本書のコードとベンチマークが、読者のエンジンでその判断をするときの出発点になれば幸いです。

## まとめ

- すべてのアロケータを P コアに固定して測り直した。専用のアロケータは `malloc` の 5〜25 倍速く、TLSF は約 1.7 倍速い
- 最悪の時間（p99.9）では、TLSF・バディ・サイズクラスが 100ns を切り、First-Fit・Best-Fit・`malloc` より大幅に良い
- 200 万回の操作の長時間シミュレーションでは、First-Fit が断片化で確保に失敗し、TLSF は Best-Fit 並みの耐性を 8 倍の速さで示した。再配置可能ヒープだけが空きを完全に取り戻した
- 寿命の違うデータを同じヒープに混ぜると、長寿命のデータが空きを分断し続ける。データを寿命で分けることが、断片化への最も効く対策
- マルチスレッドでは、1 つのロックで守ったアロケータはスケールしない。シャーディング、スレッドキャッシュ、ワーカーごとのバッファで、共有するものを減らす
