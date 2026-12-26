// 第23章：マルチスレッドのアロケータを、同じ条件で横並びに比べる。
// 64 バイトの確保と解放の組を、1〜8 スレッドで繰り返し、スループットと1回ごとの時間の分布を測る。

#include "AllocatorBenchmarks.h"

#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

struct LockedTlsfEnv
{
    LockedTlsfEnv() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock> allocator;
};

struct ShardedTlsfEnv
{
    static constexpr std::size_t kShards = 8;
    ShardedTlsfEnv()
        : buffers(kShards, std::vector<std::byte>(8_MiB)),
          allocator([this](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); })
    {
    }
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::vector<std::byte>> buffers;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

struct LockFreePoolEnv
{
    LockFreePoolEnv()
        : buffer(64_MiB), metadata(gmem::LockFreePool::MetadataSize(64_MiB / 64)),
          allocator(buffer.data(), buffer.size(), 64, 16, metadata.data(), metadata.size())
    {
    }
    auto& Get()
    {
        return allocator;
    }
    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool allocator;
};

struct ThreadCachedPoolEnv
{
    ThreadCachedPoolEnv() : buffer(64_MiB), metadata(gmem::ThreadCachedPool::MetadataSize(64_MiB / 64))
    {
        allocator.emplace(buffer.data(), buffer.size(), 64, 16, metadata.data(), metadata.size());
    }
    auto& Get()
    {
        return *allocator;
    }
    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> allocator;
};

} // namespace

using gmem::bench::BM_MultiThreadLatency;
using gmem::bench::MallocEnv;

#define GMEM_MT_LATENCY(Env) \
    BENCHMARK_TEMPLATE(BM_MultiThreadLatency, Env)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime()

GMEM_MT_LATENCY(MallocEnv);
GMEM_MT_LATENCY(LockedTlsfEnv);
GMEM_MT_LATENCY(ShardedTlsfEnv);
GMEM_MT_LATENCY(LockFreePoolEnv);
GMEM_MT_LATENCY(ThreadCachedPoolEnv);
