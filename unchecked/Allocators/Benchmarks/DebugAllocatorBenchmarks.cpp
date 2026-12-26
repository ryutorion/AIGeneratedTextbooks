#include "AllocatorBenchmarks.h"

#include "gmem/DebugAllocator.h"
#include "gmem/GuardedPageAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <source_location>
#include <stacktrace>

using namespace gmem::literals;

namespace {

// TLSF を DebugAllocator で包んだもの。第13章の TlsfEnv と同じ条件の領域を使う
struct DebugTlsfEnv
{
    DebugTlsfEnv()
        : region([this] {
              (void)arena.Initialize({.reserveSize = 128_MiB});
              return *arena.CreateRegion({.name = "DebugTlsf", .size = 64_MiB, .prefault = true});
          }()),
          allocator(*region)
    {
    }

    gmem::DebugAllocator<gmem::TlsfAllocator>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DebugAllocator<gmem::TlsfAllocator> allocator;
};

// 1回の確保と解放：GuardedPageAllocator（VirtualAlloc と VirtualFree が毎回走る）
void BM_GuardedPage_AllocDealloc(benchmark::State& state)
{
    // アドレスを使い回さないので、繰り返しの回数ぶんのアドレス空間を予約しておく
    gmem::GuardedPageAllocator allocator(64_GiB);
    const auto size = static_cast<std::size_t>(state.range(0));
    for (auto _ : state)
    {
        void* p = allocator.Allocate(size);
        benchmark::DoNotOptimize(p);
        allocator.Deallocate(p);
    }
    state.SetItemsProcessed(state.iterations());
}

// 確保した場所を記録するコスト：std::source_location（コンパイル時に決まる値をコピーするだけ）
void BM_Capture_SourceLocation(benchmark::State& state)
{
    for (auto _ : state)
    {
        auto location = std::source_location::current();
        benchmark::DoNotOptimize(location);
    }
}

// 確保した場所を記録するコスト：std::stacktrace（スタックをたどってリターンアドレスを集める）
void BM_Capture_Stacktrace(benchmark::State& state)
{
    for (auto _ : state)
    {
        auto trace = std::stacktrace::current();
        benchmark::DoNotOptimize(trace);
    }
}

// 記録したスタックトレースを、関数名とファイル名の文字列にするコスト（リークを報告するときだけ払う）
void BM_Stacktrace_ToString(benchmark::State& state)
{
    const auto trace = std::stacktrace::current();
    for (auto _ : state)
    {
        auto text = std::to_string(trace);
        benchmark::DoNotOptimize(text);
    }
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(DebugTlsfEnv);
BENCHMARK(BM_GuardedPage_AllocDealloc)->Arg(64)->Arg(4096)->Iterations(200'000);
BENCHMARK(BM_Capture_SourceLocation);
BENCHMARK(BM_Capture_Stacktrace);
BENCHMARK(BM_Stacktrace_ToString)->Unit(benchmark::kMicrosecond);
