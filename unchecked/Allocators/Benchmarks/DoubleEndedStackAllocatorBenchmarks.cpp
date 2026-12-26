#include "AllocatorBenchmarks.h"

#include "gmem/DoubleEndedStackAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::StackEnd;

namespace {

// 片方の端を、共通ベンチマークのアロケータとして見せる環境
template <StackEnd End>
struct DoubleEndedEnv
{
    DoubleEndedEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "DoubleEnded", .size = 64_MiB, .prefault = true});
        allocator = gmem::DoubleEndedStackAllocator(*region);
    }

    gmem::DoubleEndedStackAllocator::View& Get()
    {
        return view;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DoubleEndedStackAllocator allocator;
    gmem::DoubleEndedStackAllocator::View view{allocator, End};
};

using LowerEnv = DoubleEndedEnv<StackEnd::Lower>;
using UpperEnv = DoubleEndedEnv<StackEnd::Upper>;

//------------------------------------------------------------------------------
// アセットのロード：ファイルの中身（一時データ）を読み込み、解析した結果（永続データ）だけを残す。
// 一時データと永続データの確保が交互に起きるので、1つのスタックでは LIFO にならない。
//------------------------------------------------------------------------------

constexpr int kAssetCount = 256;

struct AssetSizes
{
    std::vector<std::uint32_t> file;   // ファイルの大きさ（4KB 〜 256KB）
    std::vector<std::uint32_t> parsed; // 解析後の大きさ（ファイルの 1/4 程度）
};

const AssetSizes& GetAssetSizes()
{
    static const AssetSizes sizes = [] {
        AssetSizes result;
        std::mt19937 rng(11);
        std::uniform_int_distribution<std::uint32_t> fileSize(4 * 1024, 256 * 1024);
        for (int i = 0; i < kAssetCount; ++i)
        {
            result.file.push_back(fileSize(rng));
            result.parsed.push_back(result.file.back() / 4);
        }
        return result;
    }();
    return sizes;
}

// malloc / free で同じことをする
void BM_LoadAssets_Malloc(benchmark::State& state)
{
    const AssetSizes& sizes = GetAssetSizes();
    std::vector<void*> persistent(kAssetCount);

    for (auto _ : state)
    {
        for (int i = 0; i < kAssetCount; ++i)
        {
            void* file = std::malloc(sizes.file[i]);
            std::memset(file, i, 64); // ファイルを読んだことにする
            persistent[i] = std::malloc(sizes.parsed[i]);
            std::memcpy(persistent[i], file, 64); // 解析したことにする
            std::free(file);
        }
        benchmark::ClobberMemory();
        for (void* p : persistent) // レベルのアンロード
        {
            std::free(p);
        }
    }
    state.SetItemsProcessed(state.iterations() * kAssetCount);
}
BENCHMARK(BM_LoadAssets_Malloc)->Unit(benchmark::kMicrosecond);

// ダブルエンドスタック：一時データを上に、永続データを下に積む
void BM_LoadAssets_DoubleEnded(benchmark::State& state)
{
    const AssetSizes& sizes = GetAssetSizes();
    LowerEnv env; // 下の端の環境を作り、両端を直接使う
    gmem::DoubleEndedStackAllocator& level = env.allocator;

    for (auto _ : state)
    {
        for (int i = 0; i < kAssetCount; ++i)
        {
            void* file = level.Allocate(StackEnd::Upper, sizes.file[i]);
            std::memset(file, i, 64);
            void* parsed = level.Allocate(StackEnd::Lower, sizes.parsed[i]);
            std::memcpy(parsed, file, 64);
            level.Deallocate(StackEnd::Upper, file);
        }
        benchmark::ClobberMemory();
        level.Reset(StackEnd::Lower); // レベルのアンロード
    }
    state.SetItemsProcessed(state.iterations() * kAssetCount);
    state.counters["PeakKiB"] = static_cast<double>(level.PeakUsed()) / 1024.0;
}
BENCHMARK(BM_LoadAssets_DoubleEnded)->Unit(benchmark::kMicrosecond);

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_LIFO;

// それぞれの端は LIFO のスタックなので、LIFO の共通ベンチマークだけを登録する
BENCHMARK_TEMPLATE(BM_AllocDealloc, LowerEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_AllocDealloc, UpperEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, LowerEnv)->Arg(1000);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, UpperEnv)->Arg(1000);
