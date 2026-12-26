#include "AllocatorBenchmarks.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <vector>

using namespace gmem::literals;
using gmem::FitPolicy;

namespace {

template <FitPolicy Policy>
struct FreeListEnv
{
    FreeListEnv()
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

using FirstFitEnv = FreeListEnv<FitPolicy::FirstFit>;
using NextFitEnv = FreeListEnv<FitPolicy::NextFit>;
using BestFitEnv = FreeListEnv<FitPolicy::BestFit>;

// ゲームらしいトレースを再生し、探し方ごとの「1回の確保で調べた空きブロックの数」と
// 「途中の断片化の度合い」を記録する
template <class Env>
void BM_FreeListTraceStats(benchmark::State& state)
{
    static const std::vector<gmem::bench::AllocationOp> trace = gmem::bench::MakeGameLikeTrace();

    Env env;
    gmem::FreeListAllocator& allocator = env.Get();
    std::vector<void*> slots(gmem::bench::TraceDesc{}.maxLive, nullptr);

    std::uint64_t allocations = 0;
    double fragmentationSum = 0.0;
    std::size_t samples = 0;
    std::size_t peakFreeBlocks = 0;
    const std::uint64_t stepsBefore = allocator.SearchSteps();

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < trace.size(); ++i)
        {
            const auto& op = trace[i];
            if (op.kind == gmem::bench::AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = allocator.Allocate(op.size, gmem::kDefaultAlignment);
                ++allocations;
            }
            else
            {
                allocator.Deallocate(slots[op.slot]);
            }

            // 1 万回の操作ごとに断片化の度合いを測る（計測から外す）
            if (i % 10'000 == 5'000)
            {
                state.PauseTiming();
                const auto stats = allocator.GetStats();
                fragmentationSum += stats.Fragmentation();
                peakFreeBlocks = std::max(peakFreeBlocks, stats.freeBlocks);
                ++samples;
                state.ResumeTiming();
            }
        }
    }

    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
    state.counters["steps/alloc"] =
        static_cast<double>(allocator.SearchSteps() - stepsBefore) / static_cast<double>(allocations);
    state.counters["frag%"] = 100.0 * fragmentationSum / static_cast<double>(samples);
    state.counters["freeBlocks"] = static_cast<double>(peakFreeBlocks);
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(FirstFitEnv);
GMEM_ALLOCATOR_BENCHMARKS(NextFitEnv);
GMEM_ALLOCATOR_BENCHMARKS(BestFitEnv);

BENCHMARK_TEMPLATE(BM_FreeListTraceStats, FirstFitEnv)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_FreeListTraceStats, NextFitEnv)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_FreeListTraceStats, BestFitEnv)->Unit(benchmark::kMillisecond);
