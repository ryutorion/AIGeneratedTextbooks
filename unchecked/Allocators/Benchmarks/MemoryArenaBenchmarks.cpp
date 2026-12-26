#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>

using namespace gmem::literals;

//------------------------------------------------------------------------------
// VirtualMemory：システムコールのコスト
//------------------------------------------------------------------------------

// 予約と解放。大きさによらずほぼ一定であることを確かめる
static void BM_VirtualMemory_ReserveRelease(benchmark::State& state)
{
    const auto size = static_cast<std::size_t>(state.range(0)) * 1_MiB;
    for (auto _ : state)
    {
        auto memory = gmem::VirtualMemory::Reserve(size);
        benchmark::DoNotOptimize(memory->Base());
    }
}
BENCHMARK(BM_VirtualMemory_ReserveRelease)->Arg(1)->Arg(1024)->Arg(64 * 1024)->Unit(benchmark::kMicrosecond);

// 64KB のコミットとデコミット
static void BM_VirtualMemory_CommitDecommit(benchmark::State& state)
{
    auto memory = gmem::VirtualMemory::Reserve(1_MiB);
    for (auto _ : state)
    {
        auto result = memory->Commit(0, 64_KiB);
        benchmark::DoNotOptimize(result);
        memory->Decommit(0, 64_KiB);
    }
}
BENCHMARK(BM_VirtualMemory_CommitDecommit)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// ArenaRegion：コミットの方針による違い
//------------------------------------------------------------------------------

namespace {

constexpr std::size_t kRegionSize = 16_MiB;
constexpr std::size_t kPageSize = 4_KiB;

// 領域の全ページに 1 バイトずつ書き込む
void TouchAllPages(std::byte* base, std::size_t size)
{
    for (std::size_t offset = 0; offset < size; offset += kPageSize)
    {
        base[offset] = std::byte{1};
    }
    benchmark::ClobberMemory();
}

} // namespace

// EnsureCommitted の速い経路（コミット済みの範囲）
static void BM_ArenaRegion_EnsureCommitted_FastPath(benchmark::State& state)
{
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Region", .size = kRegionSize});

    std::size_t bytes = 0;
    for (auto _ : state)
    {
        auto result = region->EnsureCommitted(bytes);
        benchmark::DoNotOptimize(result);
        bytes = (bytes + 64) & (kRegionSize - 1);
    }
}
BENCHMARK(BM_ArenaRegion_EnsureCommitted_FastPath);

// OnDemand：使いながらコミットする（コミットとファーストタッチが実行中に起きる）
static void BM_ArenaRegion_GrowOnDemand(benchmark::State& state)
{
    const auto granularity = static_cast<std::size_t>(state.range(0)) * 1_KiB;

    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({
        .name = "Region",
        .size = kRegionSize,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = granularity,
    });

    for (auto _ : state)
    {
        for (std::size_t offset = 0; offset < kRegionSize; offset += kPageSize)
        {
            (void)region->EnsureCommitted(offset + kPageSize);
            region->Base()[offset] = std::byte{1};
        }
        benchmark::ClobberMemory();

        state.PauseTiming();
        region->Shrink(0); // 次の繰り返しのために、すべてデコミットする
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kRegionSize / kPageSize));
}
BENCHMARK(BM_ArenaRegion_GrowOnDemand)->Arg(4)->Arg(64)->Arg(1024)->Unit(benchmark::kMillisecond);

// Upfront + prefault：起動時にすべて済ませた領域に書き込む
static void BM_ArenaRegion_Prefaulted(benchmark::State& state)
{
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Region", .size = kRegionSize, .prefault = true});

    for (auto _ : state)
    {
        TouchAllPages(region->Base(), kRegionSize);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kRegionSize / kPageSize));
}
BENCHMARK(BM_ArenaRegion_Prefaulted)->Unit(benchmark::kMillisecond);

// 起動時のコスト：prefault ありとなしで領域を作る
static void BM_MemoryArena_CreateRegion(benchmark::State& state)
{
    const bool prefault = state.range(0) != 0;
    for (auto _ : state)
    {
        gmem::MemoryArena arena;
        (void)arena.Initialize({.reserveSize = 64_MiB});
        auto region = arena.CreateRegion({.name = "Region", .size = kRegionSize, .prefault = prefault});
        benchmark::DoNotOptimize(region);
    }
}
BENCHMARK(BM_MemoryArena_CreateRegion)->ArgName("prefault")->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);
