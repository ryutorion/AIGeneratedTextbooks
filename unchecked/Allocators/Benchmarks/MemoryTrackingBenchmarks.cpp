#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/MemoryTracking.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <array>

using namespace gmem::literals;

namespace {

// TLSF を TrackedAllocator で包んだもの。第13章の TlsfEnv と同じ条件の領域を使う
template <gmem::NodeThreading Threading>
struct TrackedTlsfEnvT
{
    TrackedTlsfEnvT()
        : region([this] {
              (void)arena.Initialize({.reserveSize = 128_MiB});
              return *arena.CreateRegion({.name = "TrackedTlsf", .size = 64_MiB, .prefault = true});
          }()),
          allocator(node, *region)
    {
    }

    gmem::TrackedAllocator<gmem::TlsfAllocator>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::MemoryNode root{"Root"};
    gmem::MemoryNode node{"Heap", &root, 0, Threading};
    gmem::TrackedAllocator<gmem::TlsfAllocator> allocator;
};

using TrackedTlsfEnv = TrackedTlsfEnvT<gmem::NodeThreading::MultiThread>;
using TrackedTlsfSingleThreadEnv = TrackedTlsfEnvT<gmem::NodeThreading::SingleThread>;

// カウンタの更新だけのコスト。全スレッドが同じノードを更新する場合
void BM_NodeCounters_SharedNode(benchmark::State& state)
{
    static gmem::MemoryNode node("Shared");
    for (auto _ : state)
    {
        node.OnAllocate(64, gmem::MemoryTag::Untagged);
        node.OnDeallocate(64, gmem::MemoryTag::Untagged);
    }
    state.SetItemsProcessed(state.iterations());
}

// カウンタの更新だけのコスト。スレッドごとに別のノードを更新する場合
void BM_NodeCounters_PerThreadNode(benchmark::State& state)
{
    static gmem::MemoryNode root("Root");
    static std::array<gmem::MemoryNode, 8> nodes = [] {
        return std::array<gmem::MemoryNode, 8>{
            gmem::MemoryNode{"T0", &root}, gmem::MemoryNode{"T1", &root}, gmem::MemoryNode{"T2", &root},
            gmem::MemoryNode{"T3", &root}, gmem::MemoryNode{"T4", &root}, gmem::MemoryNode{"T5", &root},
            gmem::MemoryNode{"T6", &root}, gmem::MemoryNode{"T7", &root},
        };
    }();
    gmem::MemoryNode& node = nodes[static_cast<std::size_t>(state.thread_index()) % nodes.size()];
    for (auto _ : state)
    {
        node.OnAllocate(64, gmem::MemoryTag::Untagged);
        node.OnDeallocate(64, gmem::MemoryTag::Untagged);
    }
    state.SetItemsProcessed(state.iterations());
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(TrackedTlsfEnv);
GMEM_ALLOCATOR_BENCHMARKS(TrackedTlsfSingleThreadEnv);
BENCHMARK(BM_NodeCounters_SharedNode)->ThreadRange(1, 8)->UseRealTime();
BENCHMARK(BM_NodeCounters_PerThreadNode)->ThreadRange(1, 8)->UseRealTime();
