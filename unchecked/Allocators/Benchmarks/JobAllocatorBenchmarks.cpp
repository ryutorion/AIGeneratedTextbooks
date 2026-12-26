#include "AllocatorBenchmarks.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/JobSystem.h"
#include "gmem/MemoryArena.h"
#include "gmem/PerWorkerAllocators.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <cstdlib>
#include <cstring>
#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

//------------------------------------------------------------------------------
// ジョブのフレーム：毎フレーム 256 個のジョブを ParallelFor で実行する。各ジョブは、
//   1. 8KB の一時データ（作業用の配列）を確保して使い、ジョブの終わりに捨てる
//   2. 32 個の結果（各 64 バイト）を確保して書く。結果は次のフレームまで残す
// 方針ごとに、一時データと結果の確保の仕方を変える。
//------------------------------------------------------------------------------

constexpr std::size_t kJobs = 256;
constexpr std::size_t kTempBytes = 8 * 1024;
constexpr std::size_t kResultsPerJob = 32;
constexpr std::size_t kResultBytes = 64;

// 方針 1：malloc / free（結果は前のフレームの分を、次のフレームの始めに解放する）
struct MallocJobs
{
    explicit MallocJobs(std::uint32_t) : results{std::vector<void*>(kJobs * kResultsPerJob), std::vector<void*>(kJobs * kResultsPerJob)} {}

    void BeginFrame()
    {
        current ^= 1;
        for (void*& p : results[current])
        {
            std::free(p);
            p = nullptr;
        }
    }

    void RunJob(std::size_t job, std::uint32_t)
    {
        auto* temp = static_cast<std::byte*>(std::malloc(kTempBytes));
        std::memset(temp, static_cast<int>(job), kTempBytes);
        for (std::size_t r = 0; r < kResultsPerJob; ++r)
        {
            void* out = std::malloc(kResultBytes);
            std::memcpy(out, temp + r * kResultBytes, kResultBytes);
            results[current][job * kResultsPerJob + r] = out;
        }
        std::free(temp);
    }

    std::vector<void*> results[2];
    int current = 0;
};

// 方針 2：TLSF をロックで包んだ汎用ヒープ（一時データも結果も同じヒープ）
struct LockedHeapJobs
{
    explicit LockedHeapJobs(std::uint32_t)
        : results{std::vector<void*>(kJobs * kResultsPerJob), std::vector<void*>(kJobs * kResultsPerJob)}
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        heap.emplace(**arena.CreateRegion({.name = "Heap", .size = 64_MiB, .prefault = true}));
    }

    void BeginFrame()
    {
        current ^= 1;
        for (void*& p : results[current])
        {
            heap->Deallocate(p);
            p = nullptr;
        }
    }

    void RunJob(std::size_t job, std::uint32_t)
    {
        auto* temp = static_cast<std::byte*>(heap->Allocate(kTempBytes));
        std::memset(temp, static_cast<int>(job), kTempBytes);
        for (std::size_t r = 0; r < kResultsPerJob; ++r)
        {
            void* out = heap->Allocate(kResultBytes);
            std::memcpy(out, temp + r * kResultBytes, kResultBytes);
            results[current][job * kResultsPerJob + r] = out;
        }
        heap->Deallocate(temp);
    }

    gmem::MemoryArena arena;
    std::optional<gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock>> heap;
    std::vector<void*> results[2];
    int current = 0;
};

// 方針 3：ワーカーごとのスクラッチ（一時データ）と、ワーカーごとのフレームアロケータ（結果）
struct PerWorkerJobs
{
    explicit PerWorkerJobs(std::uint32_t workers)
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        frames.emplace(**arena.CreateRegion({.name = "Frames", .size = 64_MiB, .prefault = true}), workers);
        scratch.emplace(**arena.CreateRegion({.name = "Scratch", .size = 16_MiB, .prefault = true}), workers);
    }

    void BeginFrame()
    {
        frames->BeginFrame(); // 2フレーム前の結果は、まとめて捨てられる
    }

    void RunJob(std::size_t job, std::uint32_t worker)
    {
        gmem::LinearAllocator& local = scratch->ForWorker(worker);
        gmem::LinearScope scope(local); // ジョブが終わると一時データは巻き戻される
        auto* temp = static_cast<std::byte*>(local.Allocate(kTempBytes));
        std::memset(temp, static_cast<int>(job), kTempBytes);
        gmem::FrameAllocator& out = frames->ForWorker(worker);
        for (std::size_t r = 0; r < kResultsPerJob; ++r)
        {
            std::memcpy(out.Allocate(kResultBytes), temp + r * kResultBytes, kResultBytes);
        }
    }

    gmem::MemoryArena arena;
    std::optional<gmem::PerWorkerFrameAllocator> frames;
    std::optional<gmem::WorkerScratch> scratch;
};

template <class Strategy>
void BM_JobFrame(benchmark::State& state)
{
    const auto workers = static_cast<std::uint32_t>(state.range(0));
    gmem::JobSystem jobs(workers);
    Strategy strategy(workers);

    for (auto _ : state)
    {
        strategy.BeginFrame();
        jobs.ParallelFor(kJobs, 4, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
            for (std::size_t job = begin; job < end; ++job)
            {
                strategy.RunJob(job, worker);
            }
        });
    }
    state.SetItemsProcessed(state.iterations() * kJobs);
}

} // namespace

#define GMEM_JOB_FRAME(Strategy) \
    BENCHMARK_TEMPLATE(BM_JobFrame, Strategy)->ArgName("workers")->Arg(1)->Arg(2)->Arg(4)->Arg(8)->UseRealTime()->Unit(benchmark::kMicrosecond)

GMEM_JOB_FRAME(MallocJobs);
GMEM_JOB_FRAME(LockedHeapJobs);
GMEM_JOB_FRAME(PerWorkerJobs);
