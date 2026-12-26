#include "AllocatorBenchmarks.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct BuddyEnv
{
    static constexpr std::size_t kCapacity = 64_MiB;
    static constexpr std::size_t kMinBlock = 64;

    BuddyEnv() : metadata(gmem::BuddyAllocator::MetadataSize(kCapacity, kMinBlock))
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Buddy", .size = kCapacity, .prefault = true});
        heap = gmem::BuddyHeap(region->Base(), region->Size(), kMinBlock, metadata.data(), metadata.size());
    }

    gmem::BuddyHeap& Get()
    {
        return heap;
    }

    std::vector<std::byte> metadata;
    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::BuddyHeap heap;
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

//------------------------------------------------------------------------------
// テクスチャのストリーミング：2 のべき乗の大きさ（64KB 〜 4MB）のブロックを確保・解放し続ける。
// バディアロケータが得意なパターン。内部断片化がほとんど起きない
//------------------------------------------------------------------------------

constexpr int kStreamingOps = 4096;

const std::vector<std::uint32_t>& GetTextureSizes()
{
    static const std::vector<std::uint32_t> sizes = [] {
        std::vector<std::uint32_t> result;
        std::mt19937 rng(21);
        for (int i = 0; i < kStreamingOps; ++i)
        {
            result.push_back((64u * 1024u) << (rng() % 7)); // 64KB, 128KB, ..., 4MB
        }
        return result;
    }();
    return sizes;
}

template <class Env>
void BM_TextureStreaming(benchmark::State& state)
{
    const auto& sizes = GetTextureSizes();
    Env env;
    auto& allocator = env.Get();
    std::vector<void*> resident(16, nullptr); // 常に 16 枚のテクスチャが入れ替わりながら載っている
    std::mt19937 rng(5);
    std::size_t failures = 0;

    for (auto _ : state)
    {
        for (int i = 0; i < kStreamingOps; ++i)
        {
            void*& slot = resident[rng() % resident.size()];
            allocator.Deallocate(slot);
            slot = allocator.Allocate(sizes[i], 256);
            failures += slot == nullptr ? 1 : 0;
        }
    }
    for (void*& slot : resident)
    {
        allocator.Deallocate(slot);
    }
    state.SetItemsProcessed(state.iterations() * kStreamingOps);
    state.counters["failures"] = static_cast<double>(failures);
}

// 内部断片化の大きさ：ゲームらしい大きさの分布で、要求の合計に対するブロックの合計
void BM_BuddyInternalFragmentation(benchmark::State& state)
{
    BuddyEnv env;
    gmem::BuddyAllocator& buddy = env.heap.Buddy();
    std::mt19937 rng(8);
    std::size_t requested = 0;
    std::size_t reserved = 0;
    for (auto _ : state)
    {
        const std::size_t size = gmem::bench::SampleGameLikeSize(rng);
        const auto offset = buddy.AllocateOffset(size);
        requested += size;
        reserved += buddy.BlockSizeOf(offset);
        buddy.DeallocateOffset(offset);
    }
    state.counters["waste%"] = 100.0 * static_cast<double>(reserved - requested) / static_cast<double>(reserved);
}

} // namespace

using gmem::bench::BM_TraceLatency;

GMEM_ALLOCATOR_BENCHMARKS(BuddyEnv);
BENCHMARK_TEMPLATE(BM_TraceLatency, BuddyEnv)->Unit(benchmark::kMillisecond)->Iterations(20);

BENCHMARK_TEMPLATE(BM_TextureStreaming, TlsfCompareEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_TextureStreaming, BuddyEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BuddyInternalFragmentation);
