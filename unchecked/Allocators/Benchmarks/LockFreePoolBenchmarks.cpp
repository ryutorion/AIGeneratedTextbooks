#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"

#include <benchmark/benchmark.h>

#include <cstdlib>
#include <vector>

using namespace gmem::literals;

namespace {

constexpr std::size_t kBlockSize = 64;
constexpr std::size_t kPoolBytes = 64_MiB;

struct LockFreePoolEnv
{
    LockFreePoolEnv()
        : buffer(kPoolBytes), metadata(gmem::LockFreePool::MetadataSize(kPoolBytes / kBlockSize)),
          pool(buffer.data(), buffer.size(), kBlockSize, 16, metadata.data(), metadata.size())
    {
    }

    gmem::LockFreePool& Get()
    {
        return pool;
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool pool;
};

template <class Lock>
struct LockedPoolEnv
{
    LockedPoolEnv() : buffer(kPoolBytes), pool(buffer.data(), buffer.size(), kBlockSize, 16) {}

    gmem::ThreadSafeAllocator<gmem::PoolAllocator, Lock>& Get()
    {
        return pool;
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::PoolAllocator, Lock> pool;
};

} // namespace

using gmem::bench::BM_MultiThreadFixedSize;
using gmem::bench::MallocEnv;

#define GMEM_FIXED_MT_BENCHMARK(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadFixedSize, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_FIXED_MT_BENCHMARK(MallocEnv);
GMEM_FIXED_MT_BENCHMARK(LockedPoolEnv<gmem::SrwLock>);
GMEM_FIXED_MT_BENCHMARK(LockedPoolEnv<gmem::SpinLockPolicy>);
GMEM_FIXED_MT_BENCHMARK(LockFreePoolEnv);
