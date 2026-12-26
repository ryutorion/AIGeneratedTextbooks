#include "AllocatorBenchmarks.h"

#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"

#include <benchmark/benchmark.h>

#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

struct ThreadCachedPoolEnv
{
    static constexpr std::size_t kBytes = 64_MiB;
    static constexpr std::size_t kBlockSize = 64;

    ThreadCachedPoolEnv() : buffer(kBytes), metadata(gmem::ThreadCachedPool::MetadataSize(kBytes / kBlockSize))
    {
        pool.emplace(buffer.data(), buffer.size(), kBlockSize, 16, metadata.data(), metadata.size());
    }

    gmem::ThreadCachedPool& Get()
    {
        return *pool;
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> pool;
};

} // namespace

using gmem::bench::BM_MultiThreadFixedSize;

BENCHMARK_TEMPLATE(BM_MultiThreadFixedSize, ThreadCachedPoolEnv)
    ->Threads(1)
    ->Threads(2)
    ->Threads(4)
    ->Threads(8)
    ->UseRealTime();
