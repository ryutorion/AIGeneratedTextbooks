#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <memory>
#include <utility>

using namespace gmem::literals;

namespace {

// TLSF をロックで包んだ環境
template <class Lock>
struct SafeTlsfEnv
{
    SafeTlsfEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        return *arena.CreateRegion({.name = "Tlsf", .size = 64_MiB, .prefault = true});
    }

    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, Lock> allocator;
};

// サイズクラスアロケータを SRW ロックで包んだ環境
struct SafeSizeClassEnv
{
    SafeSizeClassEnv() : regions(MakeRegions(arena)), allocator(*regions.first, *regions.second) {}

    static std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> MakeRegions(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        return {small, large};
    }

    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> regions;
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock> allocator;
};

// TLSF を 8 個のシャードに分けた環境
struct ShardedTlsfEnv
{
    static constexpr std::size_t kShards = 8;
    static constexpr const char* kNames[kShards] = {"S0", "S1", "S2", "S3", "S4", "S5", "S6", "S7"};

    ShardedTlsfEnv() : arena(MakeArena()), allocator([this](std::size_t i) {
        return gmem::TlsfAllocator(**arena->CreateRegion({.name = kNames[i], .size = 16_MiB, .prefault = true}));
    })
    {
    }

    static std::unique_ptr<gmem::MemoryArena> MakeArena()
    {
        auto result = std::make_unique<gmem::MemoryArena>();
        (void)result->Initialize({.reserveSize = 256_MiB});
        return result;
    }

    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards>& Get()
    {
        return allocator;
    }

    std::unique_ptr<gmem::MemoryArena> arena;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

} // namespace

using gmem::bench::BM_MultiThreadAllocFree;
using gmem::bench::MallocEnv;

#define GMEM_MT_BENCHMARK(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadAllocFree, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_MT_BENCHMARK(MallocEnv);
// ロックのコストを見るための比較。NullLock は複数のスレッドから使えないので 1 スレッドだけ
BENCHMARK_TEMPLATE(BM_MultiThreadAllocFree, SafeTlsfEnv<gmem::NullLock>)->Threads(1)->UseRealTime();
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::MutexLock>);
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::SrwLock>);
GMEM_MT_BENCHMARK(SafeTlsfEnv<gmem::SpinLockPolicy>);
GMEM_MT_BENCHMARK(SafeSizeClassEnv);
GMEM_MT_BENCHMARK(ShardedTlsfEnv);
