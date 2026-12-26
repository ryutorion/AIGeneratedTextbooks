#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::HeapHandle;
using gmem::RelocatableHeap;

namespace {

//------------------------------------------------------------------------------
// フレームのシミュレーション：毎フレーム、生きているブロックからランダムに 10 個を解放し、
// ランダムな大きさ（64 〜 8KB）のブロックを 10 個確保する（1フレームに約 40KB が入れ替わる）。
// ヒープは 12MB で、生きている量は 5MB 前後。フレームの最後に Defragment(予算) を呼ぶ。
// 予算 0 は「確保に失敗したときだけ、全部を詰める」。
// 1フレームの時間を記録し、平均と最大（全部を詰めたフレームの停止時間）を報告する。
//------------------------------------------------------------------------------

constexpr std::size_t kHeapSize = 12_MiB;
constexpr int kOpsPerFrame = 10;

void BM_RelocatableFrames(benchmark::State& state)
{
    const auto budget = static_cast<std::size_t>(state.range(0)) * 1_KiB;
    const double ticksPerNs = gmem::bench::TscTicksPerNanosecond();

    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 32_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Reloc", .size = kHeapSize, .prefault = true});
    RelocatableHeap heap(*region, 16 * 1024);

    std::mt19937 rng(17);
    std::uniform_int_distribution<std::size_t> sizeDist(64, 8 * 1024);
    std::vector<HeapHandle> live;
    while (heap.LiveBytes() < 5_MiB)
    {
        live.push_back(heap.Allocate(sizeDist(rng)));
    }

    std::size_t fullDefrags = 0;
    std::size_t movedBytes = 0;
    std::size_t frames = 0;
    std::uint64_t maxTicks = 0;
    for (auto _ : state)
    {
        const std::uint64_t begin = __rdtsc();
        for (int i = 0; i < kOpsPerFrame; ++i)
        {
            const std::size_t index = rng() % live.size();
            heap.Free(live[index]);
            HeapHandle h = heap.Allocate(sizeDist(rng));
            if (h.IsNull())
            {
                heap.DefragmentAll(); // 末尾に空きがない：全部を詰める（大きな停止）
                ++fullDefrags;
                h = heap.Allocate(sizeDist(rng));
            }
            live[index] = h;
        }
        if (budget > 0)
        {
            movedBytes += heap.Defragment(budget); // 少しずつ詰める
        }
        maxTicks = std::max(maxTicks, __rdtsc() - begin);
        ++frames;
    }
    state.counters["fullDefrags"] = static_cast<double>(fullDefrags);
    state.counters["movedKiB/frame"] = static_cast<double>(movedBytes) / 1024.0 / static_cast<double>(frames);
    state.counters["maxFrame_us"] = static_cast<double>(maxTicks) / ticksPerNs / 1000.0;
}
BENCHMARK(BM_RelocatableFrames)->ArgName("budgetKiB")->Arg(0)->Arg(64)->Arg(256)->Iterations(20000)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// ハンドルを使うコスト：1 万個のオブジェクトの値を合計する（ポインタで持つ場合と比べる）
//------------------------------------------------------------------------------

constexpr int kObjects = 10'000;

void BM_AccessThroughHandle(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), kObjects);
    std::vector<HeapHandle> handles;
    for (int i = 0; i < kObjects; ++i)
    {
        handles.push_back(heap.Allocate(64));
        *static_cast<int*>(heap.Get(handles.back())) = i;
    }
    for (auto _ : state)
    {
        std::int64_t sum = 0;
        for (const HeapHandle h : handles)
        {
            sum += *static_cast<const int*>(heap.Get(h));
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_AccessThroughHandle);

void BM_AccessThroughPointer(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), kObjects);
    std::vector<const int*> pointers;
    for (int i = 0; i < kObjects; ++i)
    {
        const HeapHandle h = heap.Allocate(64);
        *static_cast<int*>(heap.Get(h)) = i;
        pointers.push_back(static_cast<const int*>(heap.Get(h)));
    }
    for (auto _ : state)
    {
        std::int64_t sum = 0;
        for (const int* p : pointers)
        {
            sum += *p;
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_AccessThroughPointer);

} // namespace
