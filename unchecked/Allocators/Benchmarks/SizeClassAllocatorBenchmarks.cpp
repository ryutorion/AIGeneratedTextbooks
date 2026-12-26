#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <optional>

using namespace gmem::literals;

namespace {

struct SizeClassEnv
{
    SizeClassEnv()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        allocator.emplace(*small, *large);
    }

    gmem::SizeClassAllocator& Get()
    {
        return *allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* small = nullptr;
    gmem::ArenaRegion* large = nullptr;
    std::optional<gmem::SizeClassAllocator> allocator;
};

struct TlsfCompareEnv
{
    TlsfCompareEnv()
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

// トレースを再生し、確保の合計に対する「実際に使ったメモリ」（ブロックの大きさ）の割合を測る
void BM_SizeClassWaste(benchmark::State& state)
{
    static const auto trace = gmem::bench::MakeGameLikeTrace();
    std::size_t requested = 0;
    std::size_t reserved = 0;
    for (auto _ : state)
    {
        for (const auto& op : trace)
        {
            if (op.kind == gmem::bench::AllocationOp::Kind::Allocate)
            {
                requested += op.size;
                reserved += op.size <= gmem::SizeClassAllocator::kMaxSmallSize
                                ? gmem::SizeClassAllocator::kClassSizes[gmem::SizeClassAllocator::ClassIndexFor(op.size)]
                                : op.size + 24; // 大きな確保は TLSF（ヘッダとフッタの 24 バイト）
            }
        }
    }
    state.counters["waste%"] = 100.0 * static_cast<double>(reserved - requested) / static_cast<double>(reserved);
}

} // namespace

using gmem::bench::BM_ListTraversal;
using gmem::bench::BM_TraceLatency;
using gmem::bench::MallocEnv;

GMEM_ALLOCATOR_BENCHMARKS(SizeClassEnv);
BENCHMARK_TEMPLATE(BM_TraceLatency, SizeClassEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, TlsfCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_ListTraversal, SizeClassEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_ListTraversal, TlsfCompareEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_SizeClassWaste)->Iterations(1);
