#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"

#include <benchmark/benchmark.h>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct StackEnv
{
    StackEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Stack", .size = 64_MiB, .prefault = true});
        allocator = gmem::StackAllocator(*region);
    }

    gmem::StackAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::StackAllocator allocator;
};

// 入れ子になった処理：各階層で kBlocksPerLevel 個を確保し、下の階層を処理してから、逆順に解放する。
// シーングラフの再帰的な処理や、ロード処理の入れ子を真似たもの。
constexpr int kDepth = 8;
constexpr int kBlocksPerLevel = 16;

template <class A>
void ProcessLevel(A& allocator, const std::uint32_t* sizes, int depth)
{
    std::array<void*, kBlocksPerLevel> blocks;
    for (int i = 0; i < kBlocksPerLevel; ++i)
    {
        blocks[i] = allocator.Allocate(sizes[i], gmem::kDefaultAlignment);
        static_cast<std::byte*>(blocks[i])[0] = std::byte{1};
    }
    if (depth + 1 < kDepth)
    {
        ProcessLevel(allocator, sizes + kBlocksPerLevel, depth + 1);
    }
    for (int i = kBlocksPerLevel; i > 0; --i)
    {
        allocator.Deallocate(blocks[i - 1]);
    }
}

template <class Env>
void BM_NestedLifo(benchmark::State& state)
{
    std::vector<std::uint32_t> sizes(kDepth * kBlocksPerLevel);
    std::mt19937 rng(3);
    for (auto& size : sizes)
    {
        size = gmem::bench::SampleGameLikeSize(rng);
    }

    Env env;
    auto& allocator = env.Get();
    for (auto _ : state)
    {
        ProcessLevel(allocator, sizes.data(), 0);
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * kDepth * kBlocksPerLevel);
}

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_LIFO;
using gmem::bench::MallocEnv;

// スタックアロケータは LIFO の順番でしか解放できないので、共通ベンチマークのうち
// LIFO の順番で解放するものだけを登録する（BM_Batch_FIFO と BM_GameLikeTrace は契約違反になる）
BENCHMARK_TEMPLATE(BM_AllocDealloc, StackEnv)->RangeMultiplier(4)->Range(16, 4096);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, StackEnv)->Arg(1000);

BENCHMARK_TEMPLATE(BM_NestedLifo, MallocEnv);
BENCHMARK_TEMPLATE(BM_NestedLifo, StackEnv);
