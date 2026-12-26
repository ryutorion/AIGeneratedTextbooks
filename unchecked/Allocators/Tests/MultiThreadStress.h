#pragma once

// 複数のスレッドから同時にアロケータを使い、壊れないことを確かめるストレステスト。
//   - 各スレッドが、ランダムな大きさの確保と解放を繰り返す
//   - 確保したブロックには模様を書き、解放する前に確かめる（他のスレッドに上書きされていないか）
//   - 一部のブロックは共有の箱に入れ、別のスレッドが解放する（スレッドをまたぐ解放）
// 乱数のシードはスレッドごとに固定するが、スレッドの実行の順番は毎回違うので、結果は再現しない。

#include "TestUtil.h"

#include "gmem/Alignment.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace gmem::test {

struct StressOptions
{
    int threadCount = 8;
    int operationsPerThread = 20'000;
    std::size_t maxSize = 512;
    int crossThreadPercent = 10; // 確保したブロックのうち、別のスレッドに解放を任せる割合
    std::uint32_t seed = 1000;   // 乱数の種。スレッド i は seed + i を使う
};

struct StressResult
{
    std::uint64_t allocations = 0;
    std::uint64_t failures = 0;     // Allocate が nullptr を返した回数
    std::uint64_t corruptions = 0;  // 模様が壊れていた回数
    std::uint64_t crossThreadFrees = 0;
};

template <class A>
StressResult RunMultiThreadStress(A& allocator, const StressOptions& options = {})
{
    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };

    std::mutex sharedMutex;
    std::vector<Block> shared; // 別のスレッドに解放してもらうブロック
    std::atomic<std::uint64_t> allocations{0};
    std::atomic<std::uint64_t> failures{0};
    std::atomic<std::uint64_t> corruptions{0};
    std::atomic<std::uint64_t> crossThreadFrees{0};
    std::atomic<int> ready{0};

    auto worker = [&](int threadIndex) {
        std::mt19937 rng(options.seed + static_cast<std::uint32_t>(threadIndex));
        std::vector<Block> live;

        auto release = [&](const Block& block) {
            if (!CheckPattern(block.ptr, block.size, block.seed))
            {
                corruptions.fetch_add(1, std::memory_order_relaxed);
            }
            allocator.Deallocate(block.ptr);
        };

        // 全スレッドがそろってから始める（同時に動く時間を長くする）
        ready.fetch_add(1);
        while (ready.load() < options.threadCount)
        {
            std::this_thread::yield();
        }

        for (int i = 0; i < options.operationsPerThread; ++i)
        {
            const auto roll = static_cast<int>(rng() % 100);
            if (live.empty() || roll < 50)
            {
                const std::size_t size = 1 + rng() % options.maxSize;
                const auto seed = static_cast<std::uint32_t>(threadIndex * 1'000'000 + i);
                void* ptr = allocator.Allocate(size, kDefaultAlignment);
                if (ptr == nullptr)
                {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                allocations.fetch_add(1, std::memory_order_relaxed);
                FillPattern(ptr, size, seed);
                if (static_cast<int>(rng() % 100) < options.crossThreadPercent)
                {
                    std::lock_guard guard(sharedMutex);
                    shared.push_back({ptr, size, seed});
                }
                else
                {
                    live.push_back({ptr, size, seed});
                }
            }
            else if (roll < 90)
            {
                const std::size_t index = rng() % live.size();
                release(live[index]);
                live[index] = live.back();
                live.pop_back();
            }
            else
            {
                // 共有の箱から、別のスレッドが確保したかもしれないブロックを取り出して解放する
                Block block{};
                {
                    std::lock_guard guard(sharedMutex);
                    if (shared.empty())
                    {
                        continue;
                    }
                    block = shared.back();
                    shared.pop_back();
                }
                release(block);
                crossThreadFrees.fetch_add(1, std::memory_order_relaxed);
            }
        }
        for (const Block& block : live)
        {
            release(block);
        }
    };

    std::vector<std::thread> threads;
    for (int t = 0; t < options.threadCount; ++t)
    {
        threads.emplace_back(worker, t);
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    for (const auto& block : shared)
    {
        if (!CheckPattern(block.ptr, block.size, block.seed))
        {
            corruptions.fetch_add(1, std::memory_order_relaxed);
        }
        allocator.Deallocate(block.ptr);
    }

    return {allocations.load(), failures.load(), corruptions.load(), crossThreadFrees.load()};
}

//------------------------------------------------------------------------------
// 繰り返しの回数と乱数の種を、環境変数で変えられるようにする。
//   GMEM_STRESS_ROUNDS：繰り返す回数（既定 3）。夜間のテストでは大きくする
//   GMEM_STRESS_SEED：最初の種（既定 1000）。失敗した種を指定して再実行する
//------------------------------------------------------------------------------

inline std::uint32_t EnvironmentValue(const char* name, std::uint32_t defaultValue)
{
    char buffer[32]{};
    std::size_t length = 0;
    if (::getenv_s(&length, buffer, sizeof(buffer), name) != 0 || length == 0)
    {
        return defaultValue;
    }
    return static_cast<std::uint32_t>(std::strtoul(buffer, nullptr, 10));
}

inline int StressRounds()
{
    return static_cast<int>(EnvironmentValue("GMEM_STRESS_ROUNDS", 3));
}

inline std::uint32_t StressSeed()
{
    return EnvironmentValue("GMEM_STRESS_SEED", 1000);
}

} // namespace gmem::test
