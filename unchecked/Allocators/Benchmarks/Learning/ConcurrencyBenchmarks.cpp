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
