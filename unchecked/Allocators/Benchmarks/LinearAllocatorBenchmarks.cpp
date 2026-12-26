#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

using namespace gmem::literals;

namespace {

// アリーナの領域を管理するリニアアロケータの環境。
// ゲームらしいトレースの確保の合計（約 34MB）が余裕を持って収まる大きさにし、起動時にページに触れておく
struct LinearEnv
{
    static constexpr bool kResetEachIteration = true; // 個別の解放ではメモリが戻らない

    LinearEnv()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        region = *arena.CreateRegion({.name = "Linear", .size = 128_MiB, .prefault = true});
        allocator = gmem::LinearAllocator(*region);
    }

    gmem::LinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::LinearAllocator allocator;
};

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(LinearEnv);

using gmem::bench::BM_FrameScenario;
using gmem::bench::BM_ListTraversal;
using gmem::bench::MallocEnv;

// 1フレームの一時データ（確保して使い、まとめて捨てる）
BENCHMARK_TEMPLATE(BM_FrameScenario, MallocEnv)->Arg(10'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_FrameScenario, LinearEnv)->Arg(10'000)->Unit(benchmark::kMicrosecond);

// 確保した後のアクセスの速さ（20 万ノード ≒ 12.8MB の連結リストをたどる）
BENCHMARK_TEMPLATE(BM_ListTraversal, MallocEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_ListTraversal, LinearEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);

// 一時的な作業領域：LinearScope で関数の中だけ使う
static void BM_LinearScope_TemporaryBuffer(benchmark::State& state)
{
    LinearEnv env;
    gmem::LinearAllocator& allocator = env.Get();

    for (auto _ : state)
    {
        gmem::LinearScope scope(allocator);
        auto* buffer = static_cast<float*>(allocator.Allocate(256 * sizeof(float), 64));
        buffer[0] = 1.0f;
        benchmark::DoNotOptimize(buffer);
    }
}
BENCHMARK(BM_LinearScope_TemporaryBuffer);
