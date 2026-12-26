#include "AllocatorBenchmarks.h"

#include "gmem/FrameAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <cstdlib>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct DoubleBufferedEnv
{
    static constexpr bool kResetEachIteration = true; // 個別の解放ではメモリが戻らない

    DoubleBufferedEnv()
    {
        (void)arena.Initialize({.reserveSize = 64_MiB});
        region = *arena.CreateRegion({.name = "Frames", .size = 2 * 16_MiB, .prefault = true});
        allocator = gmem::FrameAllocator(*region, 2);
    }

    gmem::FrameAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FrameAllocator allocator;
};

//------------------------------------------------------------------------------
// ダブルバッファのフレームループ：
//   毎フレーム kBlocksPerFrame 個のブロックを確保して書き込み、
//   前のフレームのブロックを読む（描画スレッドが1フレーム遅れて読むのを真似る）。
//   データは2フレーム生きる。
//------------------------------------------------------------------------------

constexpr std::size_t kBlocksPerFrame = 10'000;

const std::vector<std::uint32_t>& GetFrameSizes()
{
    static const std::vector<std::uint32_t> sizes = [] {
        std::vector<std::uint32_t> result(kBlocksPerFrame);
        std::mt19937 rng(5);
        for (auto& size : result)
        {
            size = gmem::bench::SampleGameLikeSize(rng);
        }
        return result;
    }();
    return sizes;
}

// 前のフレームのブロックの先頭を読んで合計する
std::uint64_t ReadPreviousFrame(const std::vector<void*>& blocks)
{
    std::uint64_t sum = 0;
    for (const void* block : blocks)
    {
        if (block != nullptr)
        {
            sum += static_cast<std::uint64_t>(*static_cast<const std::byte*>(block));
        }
    }
    return sum;
}

void BM_DoubleBufferedFrame_Malloc(benchmark::State& state)
{
    const auto& sizes = GetFrameSizes();
    std::vector<void*> frames[2] = {std::vector<void*>(kBlocksPerFrame, nullptr),
                                    std::vector<void*>(kBlocksPerFrame, nullptr)};
    std::size_t current = 0;

    for (auto _ : state)
    {
        // 新しいフレーム：2フレーム前のブロックを1つずつ解放する
        current ^= 1;
        for (void*& block : frames[current])
        {
            std::free(block);
            block = nullptr;
        }

        for (std::size_t i = 0; i < kBlocksPerFrame; ++i)
        {
            frames[current][i] = std::malloc(sizes[i]);
            *static_cast<std::byte*>(frames[current][i]) = std::byte{1};
        }
        benchmark::DoNotOptimize(ReadPreviousFrame(frames[current ^ 1]));
    }
    for (auto& frame : frames)
    {
        for (void* block : frame)
        {
            std::free(block);
        }
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kBlocksPerFrame));
}
BENCHMARK(BM_DoubleBufferedFrame_Malloc)->Unit(benchmark::kMicrosecond);

void BM_DoubleBufferedFrame_FrameAllocator(benchmark::State& state)
{
    const auto& sizes = GetFrameSizes();
    DoubleBufferedEnv env;
    gmem::FrameAllocator& frames = env.Get();
    std::vector<void*> blocks[2] = {std::vector<void*>(kBlocksPerFrame, nullptr),
                                    std::vector<void*>(kBlocksPerFrame, nullptr)};
    std::size_t current = 0;

    for (auto _ : state)
    {
        // 新しいフレーム：2フレーム前のデータはまとめて捨てられる
        frames.BeginFrame();
        current ^= 1;

        for (std::size_t i = 0; i < kBlocksPerFrame; ++i)
        {
            blocks[current][i] = frames.Allocate(sizes[i]);
            *static_cast<std::byte*>(blocks[current][i]) = std::byte{1};
        }
        benchmark::DoNotOptimize(ReadPreviousFrame(blocks[current ^ 1]));
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kBlocksPerFrame));
    state.counters["PeakPerFrameKiB"] = static_cast<double>(frames.PeakPerFrame()) / 1024.0;
}
BENCHMARK(BM_DoubleBufferedFrame_FrameAllocator)->Unit(benchmark::kMicrosecond);

} // namespace

using gmem::bench::BM_AllocDealloc;
BENCHMARK_TEMPLATE(BM_AllocDealloc, DoubleBufferedEnv)->Arg(64);
