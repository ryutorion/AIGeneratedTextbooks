#include "AllocatorBenchmarks.h"

#include <benchmark/benchmark.h>

#include <cstdlib>

// 比較の基準（ベースライン）として、malloc / free の速さを測る。
static void BM_MallocFree(benchmark::State& state)
{
    const auto size = static_cast<std::size_t>(state.range(0));
    for (auto _ : state)
    {
        void* p = std::malloc(size);
        benchmark::DoNotOptimize(p);
        std::free(p);
    }
}
BENCHMARK(BM_MallocFree)->RangeMultiplier(4)->Range(16, 4096);

// new / delete も測っておく。MSVC の operator new は内部で malloc を呼ぶ
static void BM_NewDelete(benchmark::State& state)
{
    const auto size = static_cast<std::size_t>(state.range(0));
    for (auto _ : state)
    {
        auto* p = new std::byte[size];
        benchmark::DoNotOptimize(p);
        delete[] p;
    }
}
BENCHMARK(BM_NewDelete)->RangeMultiplier(4)->Range(16, 4096);

// MallocEnv は AllocatorBenchmarks.h で定義している
using gmem::bench::MallocEnv;
GMEM_ALLOCATOR_BENCHMARKS(MallocEnv);
