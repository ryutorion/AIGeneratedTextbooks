#include "AllocatorBenchmarks.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

using namespace gmem::literals;

namespace {

struct TlsfEnv
{
    TlsfEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Tlsf", .size = 64_MiB, .prefault = true});
        allocator = gmem::TlsfAllocator(*region);
    }

    gmem::TlsfAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::TlsfAllocator allocator;
};

// 比較用：第12章の First-Fit と Best-Fit（同じ条件の領域）
template <gmem::FitPolicy Policy>
struct FreeListCompareEnv
{
    FreeListCompareEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "FreeList", .size = 64_MiB, .prefault = true});
        allocator = gmem::FreeListAllocator(*region, Policy);
    }

    gmem::FreeListAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FreeListAllocator allocator;
};

using FirstFitCompareEnv = FreeListCompareEnv<gmem::FitPolicy::FirstFit>;
using BestFitCompareEnv = FreeListCompareEnv<gmem::FitPolicy::BestFit>;

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(TlsfEnv);

using gmem::bench::BM_TraceLatency;
using gmem::bench::MallocEnv;

// 1回ごとの時間の分布（最悪の場合の時間を比べる）
BENCHMARK_TEMPLATE(BM_TraceLatency, MallocEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, FirstFitCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, BestFitCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, TlsfEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
