#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StlAdapters.h"

#include <benchmark/benchmark.h>

#include <map>
#include <memory_resource>
#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

constexpr int kElements = 10'000;

struct SizeClassStorage
{
    SizeClassStorage()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        allocator.emplace(*small, *large);
    }

    gmem::MemoryArena arena;
    std::optional<gmem::SizeClassAllocator> allocator;
};

//------------------------------------------------------------------------------
// std::map に 1 万個を挿入して、全部を捨てる（ノードの確保と解放が 1 万回ずつ起きる）
//------------------------------------------------------------------------------

void BM_MapInsert_StdAllocator(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::map<int, int> map;
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_StdAllocator)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_PmrUnsynchronizedPool(benchmark::State& state)
{
    std::pmr::unsynchronized_pool_resource pool; // 標準ライブラリのプール（上流は new_delete_resource）
    for (auto _ : state)
    {
        std::pmr::map<int, int> map(&pool);
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_PmrUnsynchronizedPool)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_PmrSizeClass(benchmark::State& state)
{
    SizeClassStorage storage;
    gmem::MemoryResourceAdapter resource(*storage.allocator);
    for (auto _ : state)
    {
        std::pmr::map<int, int> map(&resource);
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_PmrSizeClass)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_StlAllocatorSizeClass(benchmark::State& state)
{
    SizeClassStorage storage;
    using Alloc = gmem::StlAllocator<std::pair<const int, int>, gmem::SizeClassAllocator>;
    for (auto _ : state)
    {
        std::map<int, int, std::less<>, Alloc> map{Alloc(*storage.allocator)};
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_StlAllocatorSizeClass)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// フレームの一時的な配列：std::vector に 1 万個を push_back して捨てる
//------------------------------------------------------------------------------

void BM_VectorPushBack_StdAllocator(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::vector<int> values;
        for (int i = 0; i < kElements; ++i)
        {
            values.push_back(i);
        }
        benchmark::DoNotOptimize(values.data());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_StdAllocator)->Unit(benchmark::kMicrosecond);

void BM_VectorPushBack_PmrMonotonic(benchmark::State& state)
{
    std::vector<std::byte> buffer(1_MiB);
    for (auto _ : state)
    {
        // 標準ライブラリのリニアアロケータ（monotonic_buffer_resource）
        std::pmr::monotonic_buffer_resource monotonic(buffer.data(), buffer.size(), std::pmr::null_memory_resource());
        std::pmr::vector<int> values(&monotonic);
        for (int i = 0; i < kElements; ++i)
        {
            values.push_back(i);
        }
        benchmark::DoNotOptimize(values.data());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_PmrMonotonic)->Unit(benchmark::kMicrosecond);

void BM_VectorPushBack_StlAllocatorLinear(benchmark::State& state)
{
    std::vector<std::byte> buffer(1_MiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    using Alloc = gmem::StlAllocator<int, gmem::LinearAllocator>;
    for (auto _ : state)
    {
        {
            std::vector<int, Alloc> values{Alloc(linear)};
            for (int i = 0; i < kElements; ++i)
            {
                values.push_back(i);
            }
            benchmark::DoNotOptimize(values.data());
        }
        linear.Reset(); // フレームの終わり
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_StlAllocatorLinear)->Unit(benchmark::kMicrosecond);

} // namespace
