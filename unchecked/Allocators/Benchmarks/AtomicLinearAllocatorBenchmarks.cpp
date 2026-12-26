#include "AllocatorBenchmarks.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"

#include <benchmark/benchmark.h>

#include <atomic>
#include <barrier>
#include <cstdlib>
#include <thread>
#include <vector>

using namespace gmem::literals;

namespace {

//------------------------------------------------------------------------------
// 並列のフレーム：ワーカーのスレッドが、毎フレーム一斉に 64 バイトの一時データを 4096 個ずつ確保して書き込む。
// 全ワーカーが終わったら、メインスレッドがフレームを終える（Reset）。
// 1回の繰り返しが1フレーム。ワーカーは std::barrier でフレームの始めと終わりをそろえる。
//------------------------------------------------------------------------------

constexpr int kBlocksPerWorker = 4096;
constexpr std::size_t kBlockSize = 64;

// 各方針は、フレームごとにワーカーが作る Worker を持つ。Worker の Allocate で確保し、
// EndFrame でそのワーカーのフレームを終える（malloc では自分のブロックを解放する）

// 方針 1：アトミックリニアアロケータ（全ワーカーが1つのオフセットを fetch_add する）
struct AtomicLinearStrategy
{
    AtomicLinearStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(AtomicLinearStrategy& s) noexcept : strategy(s) {}
        void* Allocate(std::size_t size) noexcept
        {
            return strategy.allocator.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        AtomicLinearStrategy& strategy;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

// 方針 2：アトミックリニアアロケータ + ワーカーごとの LocalBuffer（64KB のチャンク単位で fetch_add する）
struct AtomicLinearLocalStrategy
{
    AtomicLinearLocalStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(AtomicLinearLocalStrategy& s) noexcept : local(s.allocator) {}
        void* Allocate(std::size_t size) noexcept
        {
            return local.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        gmem::AtomicLinearAllocator::LocalBuffer local;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

// 方針 3：リニアアロケータをロックで包む
template <class Lock>
struct LockedLinearStrategy
{
    LockedLinearStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(LockedLinearStrategy& s) noexcept : strategy(s) {}
        void* Allocate(std::size_t size) noexcept
        {
            return strategy.allocator.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        LockedLinearStrategy& strategy;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::LinearAllocator, Lock> allocator;
};

// 方針 4：malloc / free（各ワーカーが、自分の確保したブロックをフレームの終わりに解放する）
struct MallocStrategy
{
    struct Worker
    {
        explicit Worker(MallocStrategy&) noexcept {}
        void* Allocate(std::size_t size) noexcept
        {
            return std::malloc(size);
        }
        void EndFrame(std::vector<void*>& blocks) noexcept
        {
            for (void* p : blocks)
            {
                std::free(p);
            }
        }
    };

    void EndFrame() noexcept {}
};

template <class Strategy>
void BM_ParallelFrame(benchmark::State& state)
{
    const auto workerCount = static_cast<int>(state.range(0));
    Strategy strategy;
    std::barrier frameStart(workerCount + 1);
    std::barrier frameEnd(workerCount + 1);
    std::atomic<bool> stop{false};

    std::vector<std::jthread> workers;
    for (int w = 0; w < workerCount; ++w)
    {
        workers.emplace_back([&] {
            std::vector<void*> blocks(kBlocksPerWorker);
            for (;;)
            {
                frameStart.arrive_and_wait();
                if (stop.load(std::memory_order_relaxed))
                {
                    return;
                }
                typename Strategy::Worker worker(strategy);
                for (int i = 0; i < kBlocksPerWorker; ++i)
                {
                    blocks[i] = worker.Allocate(kBlockSize);
                    static_cast<std::byte*>(blocks[i])[0] = std::byte{1}; // 一時データを書く
                }
                worker.EndFrame(blocks);
                frameEnd.arrive_and_wait();
            }
        });
    }

    for (auto _ : state)
    {
        frameStart.arrive_and_wait(); // ワーカーを一斉に走らせる
        frameEnd.arrive_and_wait();   // 全員が終わるのを待つ
        strategy.EndFrame();          // フレームの区切り：誰も確保していないので Reset できる
    }

    stop.store(true, std::memory_order_relaxed);
    frameStart.arrive_and_wait();
    state.SetItemsProcessed(state.iterations() * workerCount * kBlocksPerWorker);
}

} // namespace

#define GMEM_PARALLEL_FRAME(Strategy) \
    BENCHMARK_TEMPLATE(BM_ParallelFrame, Strategy)->ArgName("workers")->Arg(1)->Arg(2)->Arg(4)->Arg(8)->UseRealTime()->Unit(benchmark::kMicrosecond)

GMEM_PARALLEL_FRAME(MallocStrategy);
GMEM_PARALLEL_FRAME(LockedLinearStrategy<gmem::SrwLock>);
GMEM_PARALLEL_FRAME(LockedLinearStrategy<gmem::SpinLockPolicy>);
GMEM_PARALLEL_FRAME(AtomicLinearStrategy);
GMEM_PARALLEL_FRAME(AtomicLinearLocalStrategy);
