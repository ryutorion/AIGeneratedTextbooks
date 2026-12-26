#pragma once

//------------------------------------------------------------------------------
// どのアロケータにも使える、共通のベンチマーク。
//
// 使い方：アロケータごとに「環境」クラスを作り、マクロで登録する。
//
//   struct LinearEnv
//   {
//       LinearEnv();                  // アロケータを準備する（計測には含まれない）
//       gmem::LinearAllocator& Get(); // 測るアロケータを返す
//   };
//
//   GMEM_ALLOCATOR_BENCHMARKS(LinearEnv);
//
// 個別の解放でメモリが戻らないアロケータ（リニア、フレーム）は、環境クラスで
//   static constexpr bool kResetEachIteration = true;
// を宣言する。各繰り返しの最後に Reset し、その時間も計測に含む。
//------------------------------------------------------------------------------

#include "AllocationTrace.h"

#include "gmem/Allocator.h"
#include "gmem/MallocAllocator.h"

#include <benchmark/benchmark.h>

#include <intrin.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <type_traits>
#include <vector>

namespace gmem::bench {

// 比較の基準になる MallocAllocator の環境
struct MallocEnv
{
    MallocAllocator& Get()
    {
        return allocator;
    }

    MallocAllocator allocator;
};

// 環境クラスが kResetEachIteration = true を宣言しているか
template <class Env>
inline constexpr bool kResetEachIteration = [] {
    if constexpr (requires { Env::kResetEachIteration; })
    {
        return Env::kResetEachIteration;
    }
    else
    {
        return false;
    }
}();

// 個別の解放でメモリが戻らないアロケータだけ、繰り返しの区切りで Reset する。
// Reset を持っていても、個別に解放できるアロケータでは呼ばない（Reset が重いアロケータもあるため）
template <class Env, class A>
void ResetIfNeeded(A& allocator) noexcept
{
    if constexpr (kResetEachIteration<Env>)
    {
        allocator.Reset();
    }
}

// 同じ大きさの確保と解放を1回ずつ繰り返す。最も単純で、アロケータにとって最も有利なパターン
template <class Env>
void BM_AllocDealloc(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto size = static_cast<std::size_t>(state.range(0));

    for (auto _ : state)
    {
        void* p = allocator.Allocate(size, kDefaultAlignment);
        benchmark::DoNotOptimize(p);
        allocator.Deallocate(p);
        ResetIfNeeded<Env>(allocator);
    }
    state.SetItemsProcessed(state.iterations());
}

// count 個を続けて確保し、確保と逆の順番（LIFO）で解放する。スタック的な使い方
template <class Env>
void BM_Batch_LIFO(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto count = static_cast<std::size_t>(state.range(0));
    std::vector<void*> blocks(count);

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            blocks[i] = allocator.Allocate(64, kDefaultAlignment);
        }
        benchmark::DoNotOptimize(blocks.data());
        for (std::size_t i = count; i > 0; --i)
        {
            allocator.Deallocate(blocks[i - 1]);
        }
        ResetIfNeeded<Env>(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}

// count 個を続けて確保し、確保と同じ順番（FIFO）で解放する。キュー的な使い方
template <class Env>
void BM_Batch_FIFO(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto count = static_cast<std::size_t>(state.range(0));
    std::vector<void*> blocks(count);

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            blocks[i] = allocator.Allocate(64, kDefaultAlignment);
        }
        benchmark::DoNotOptimize(blocks.data());
        for (std::size_t i = 0; i < count; ++i)
        {
            allocator.Deallocate(blocks[i]);
        }
        ResetIfNeeded<Env>(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}

// ゲームらしいトレース（大きさも解放の順番もばらばら）を再生する
template <class Env>
void BM_GameLikeTrace(benchmark::State& state)
{
    static const std::vector<AllocationOp> trace = MakeGameLikeTrace();

    Env env;
    auto& allocator = env.Get();
    std::vector<void*> slots(TraceDesc{}.maxLive, nullptr);

    for (auto _ : state)
    {
        for (const AllocationOp& op : trace)
        {
            if (op.kind == AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = allocator.Allocate(op.size, kDefaultAlignment);
            }
            else
            {
                allocator.Deallocate(slots[op.slot]);
            }
        }
        benchmark::DoNotOptimize(slots.data());
        ResetIfNeeded<Env>(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
}

//------------------------------------------------------------------------------
// 個別に登録して使うベンチマーク（共通マクロには含めない）
//------------------------------------------------------------------------------

// 1フレームの一時データ：ゲームらしい大きさのブロックを count 個確保して使い、フレームの終わりに全部捨てる
template <class Env>
void BM_FrameScenario(benchmark::State& state)
{
    const auto count = static_cast<std::size_t>(state.range(0));
    std::vector<std::uint32_t> sizes(count);
    std::mt19937 rng(42);
    for (auto& size : sizes)
    {
        size = SampleGameLikeSize(rng);
    }

    Env env;
    auto& allocator = env.Get();
    std::vector<void*> blocks(count);

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            blocks[i] = allocator.Allocate(sizes[i], kDefaultAlignment);
            static_cast<std::byte*>(blocks[i])[0] = std::byte{1}; // 使ったことにする
        }
        benchmark::ClobberMemory();

        // フレームの終わり：個別に解放するか、まとめて捨てる
        if constexpr (ResettableAllocator<std::remove_reference_t<decltype(allocator)>>)
        {
            allocator.Reset();
        }
        else
        {
            for (void* block : blocks)
            {
                allocator.Deallocate(block);
            }
        }
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}

// 確保した後のアクセスの速さ：連結リストのノードを確保し、たどる時間だけを測る。
// ノードの確保の合間に、他のシステムが malloc で大きさのばらばらなメモリを確保・解放する。
template <class Env>
void BM_ListTraversal(benchmark::State& state)
{
    struct Node
    {
        Node* next;
        std::uint64_t payload[7]; // ノード全体で 64 バイト
    };
    const auto count = static_cast<std::size_t>(state.range(0));

    Env env;
    auto& allocator = env.Get();
    std::mt19937 rng(7);
    std::vector<void*> noise;

    Node* head = nullptr;
    Node** tail = &head;
    for (std::size_t i = 0; i < count; ++i)
    {
        auto* node = static_cast<Node*>(allocator.Allocate(sizeof(Node), alignof(Node)));
        *node = Node{nullptr, {i}};
        *tail = node;
        tail = &node->next;

        noise.push_back(std::malloc(SampleGameLikeSize(rng))); // 他のシステムの確保
        if (rng() % 2 == 0)
        {
            const std::size_t victim = rng() % noise.size(); // 他のシステムの解放（穴があく）
            std::free(noise[victim]);
            noise[victim] = noise.back();
            noise.pop_back();
        }
    }

    for (auto _ : state)
    {
        std::uint64_t sum = 0;
        for (const Node* node = head; node != nullptr; node = node->next)
        {
            sum += node->payload[0];
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));

    for (void* p : noise)
    {
        std::free(p);
    }
    for (Node* node = head; node != nullptr;)
    {
        Node* next = node->next;
        allocator.Deallocate(node);
        node = next;
    }
}

//------------------------------------------------------------------------------
// 1回ごとの時間（レイテンシ）の分布：ゲームらしいトレースを再生し、確保と解放の1回ごとの時間を記録して、
// 中央値・99 パーセンタイル・99.9 パーセンタイル・最大値を報告する。
// 時間は CPU のタイムスタンプカウンタ（rdtsc）で測り、起動時に測った周波数でナノ秒に直す。
//------------------------------------------------------------------------------

// タイムスタンプカウンタの 1 ナノ秒あたりのカウント数を、steady_clock と比べて求める
inline double TscTicksPerNanosecond()
{
    static const double ticksPerNs = [] {
        const auto start = std::chrono::steady_clock::now();
        const std::uint64_t tscStart = __rdtsc();
        while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(50))
        {
        }
        const std::uint64_t tscEnd = __rdtsc();
        const auto elapsed = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start);
        return static_cast<double>(tscEnd - tscStart) / elapsed.count();
    }();
    return ticksPerNs;
}

template <class Env>
void BM_TraceLatency(benchmark::State& state)
{
    static const std::vector<AllocationOp> trace = MakeGameLikeTrace();
    const double ticksPerNs = TscTicksPerNanosecond();

    Env env;
    auto& allocator = env.Get();
    std::vector<void*> slots(TraceDesc{}.maxLive, nullptr);
    std::vector<std::uint32_t> ticks;
    ticks.reserve(trace.size() * 8);

    for (auto _ : state)
    {
        for (const AllocationOp& op : trace)
        {
            const std::uint64_t begin = __rdtsc();
            if (op.kind == AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = allocator.Allocate(op.size, kDefaultAlignment);
            }
            else
            {
                allocator.Deallocate(slots[op.slot]);
            }
            const std::uint64_t end = __rdtsc();
            if (ticks.size() < ticks.capacity())
            {
                ticks.push_back(static_cast<std::uint32_t>(std::min<std::uint64_t>(end - begin, UINT32_MAX)));
            }
        }
        ResetIfNeeded<Env>(allocator);
    }

    std::sort(ticks.begin(), ticks.end());
    auto percentile = [&](double p) {
        const auto index = static_cast<std::size_t>(p * static_cast<double>(ticks.size() - 1));
        return static_cast<double>(ticks[index]) / ticksPerNs;
    };
    state.counters["p50_ns"] = percentile(0.50);
    state.counters["p99_ns"] = percentile(0.99);
    state.counters["p99.9_ns"] = percentile(0.999);
    state.counters["max_ns"] = static_cast<double>(ticks.back()) / ticksPerNs;
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
}

//------------------------------------------------------------------------------
// 複数のスレッドから1つのアロケータを使う：各スレッドが、ゲームらしい大きさのブロックを
// 16 個確保してから 16 個解放する、を繰り返す。->Threads(n) と ->UseRealTime() を付けて登録する。
// 環境はスレッド 0 がループの前に作り、ループの後に壊す（ループの始めと終わりで全スレッドがそろう）。
//------------------------------------------------------------------------------

template <class Env>
void BM_MultiThreadAllocFree(benchmark::State& state)
{
    static Env* s_env = nullptr;
    if (state.thread_index() == 0)
    {
        s_env = new Env();
    }

    constexpr int kBlocks = 16;
    std::vector<std::uint32_t> sizes(1024);
    std::mt19937 rng(static_cast<std::uint32_t>(state.thread_index()));
    for (auto& size : sizes)
    {
        size = SampleGameLikeSize(rng);
    }
    void* blocks[kBlocks];
    std::size_t cursor = 0;

    for (auto _ : state)
    {
        auto& allocator = s_env->Get();
        for (int i = 0; i < kBlocks; ++i)
        {
            blocks[i] = allocator.Allocate(sizes[(cursor + static_cast<std::size_t>(i)) % sizes.size()],
                                           kDefaultAlignment);
        }
        benchmark::DoNotOptimize(blocks);
        for (int i = 0; i < kBlocks; ++i)
        {
            allocator.Deallocate(blocks[i]);
        }
        cursor += kBlocks;
    }
    state.SetItemsProcessed(state.iterations() * kBlocks);

    if (state.thread_index() == 0)
    {
        delete s_env;
        s_env = nullptr;
    }
}

//------------------------------------------------------------------------------
// 固定長（64 バイト）のブロックを、複数のスレッドから 16 個確保して 16 個解放する（第20章、第21章）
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
            block = allocator.Allocate(64, 16);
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

//------------------------------------------------------------------------------
// 競合の中での1回ごとの時間（第23章）：各スレッドが 64 バイトの確保と解放の組を繰り返し、
// 組ごとの時間を rdtsc で測る。各スレッドの p50 / p99 / p99.9 を、全スレッドで平均して報告する
//------------------------------------------------------------------------------

template <class Env>
void BM_MultiThreadLatency(benchmark::State& state)
{
    static Env* s_env = nullptr;
    if (state.thread_index() == 0)
    {
        s_env = new Env();
    }
    const double ticksPerNs = TscTicksPerNanosecond();
    std::vector<std::uint32_t> ticks;
    ticks.reserve(1 << 20);

    for (auto _ : state)
    {
        auto& allocator = s_env->Get();
        const std::uint64_t begin = __rdtsc();
        void* p = allocator.Allocate(64, 16);
        benchmark::DoNotOptimize(p);
        allocator.Deallocate(p);
        const std::uint64_t end = __rdtsc();
        if (ticks.size() < ticks.capacity())
        {
            ticks.push_back(static_cast<std::uint32_t>(std::min<std::uint64_t>(end - begin, UINT32_MAX)));
        }
    }

    std::sort(ticks.begin(), ticks.end());
    auto percentile = [&](double q) {
        return static_cast<double>(ticks[static_cast<std::size_t>(q * static_cast<double>(ticks.size() - 1))]) /
               ticksPerNs;
    };
    state.counters["p50_ns"] = benchmark::Counter(percentile(0.50), benchmark::Counter::kAvgThreads);
    state.counters["p99_ns"] = benchmark::Counter(percentile(0.99), benchmark::Counter::kAvgThreads);
    state.counters["p99.9_ns"] = benchmark::Counter(percentile(0.999), benchmark::Counter::kAvgThreads);
    state.SetItemsProcessed(state.iterations());

    if (state.thread_index() == 0)
    {
        delete s_env;
        s_env = nullptr;
    }
}

} // namespace gmem::bench

// 共通ベンチマークをまとめて登録する。
// BENCHMARK_TEMPLATE は関数名をトークンとして連結するので、名前空間付きの名前を渡せない。
// そこで using 宣言で関数名を持ち込んでから登録する。
#define GMEM_ALLOCATOR_BENCHMARKS(Env)                                             \
    using ::gmem::bench::BM_AllocDealloc;                                          \
    using ::gmem::bench::BM_Batch_LIFO;                                            \
    using ::gmem::bench::BM_Batch_FIFO;                                            \
    using ::gmem::bench::BM_GameLikeTrace;                                         \
    BENCHMARK_TEMPLATE(BM_AllocDealloc, Env)->RangeMultiplier(4)->Range(16, 4096); \
    BENCHMARK_TEMPLATE(BM_Batch_LIFO, Env)->Arg(1000);                             \
    BENCHMARK_TEMPLATE(BM_Batch_FIFO, Env)->Arg(1000);                             \
    BENCHMARK_TEMPLATE(BM_GameLikeTrace, Env)->Unit(benchmark::kMicrosecond)
