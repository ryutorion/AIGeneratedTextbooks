# 第22章 ジョブシステムと連携するアロケータ

[← 前章：スレッドローカルキャッシュ付きアロケータ](chapter21.md) ｜ [目次へ戻る](README.md) ｜ [次章：マルチスレッドアロケータの検証 →](chapter23.md)

ここまでの第3部では、「どのスレッドからでも使えるアロケータ」を作ってきました。しかし、ゲームエンジンのマルチスレッドの多くは、**ジョブシステム**という決まった形で行われます。決まった数のワーカーのスレッドがあり、メインスレッドがフレームごとに仕事（ジョブ）を配り、全部が終わるのを待つ、という形です。

この形を前提にすると、アロケータの設計はずっと単純になります。ワーカーの数は決まっていて、各ジョブはどのワーカーで動いているかを知っていて、フレームの区切りでは全ワーカーが止まっています。本章では、この性質を使って、**同期をまったく使わない**マルチスレッドのアロケータを作ります。

## 22.1 最小のジョブシステム

アロケータの話の前に、本章で使う最小限のジョブシステムを作ります。本格的なジョブシステム（ワークスティーリング、依存関係、ファイバーなど）は本書の範囲を超えるので、`ParallelFor` だけを持つ単純なものです。

**`Allocators/include/gmem/JobSystem.h`**（新規）

```cpp
#pragma once

#include "gmem/Assert.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace gmem {

//------------------------------------------------------------------------------
// JobSystem
//   第22章のための、最小限のジョブシステム。決まった数のワーカーのスレッドを持ち、
//   ParallelFor で範囲を分割して並列に処理する。各ジョブには、処理するワーカーの番号が渡される。
//   ジョブの入れ物は作るときに確保しておき、実行中はメモリを確保しない（std::function も使わない）。
//------------------------------------------------------------------------------

class JobSystem
{
public:
    explicit JobSystem(std::uint32_t workerCount, std::size_t maxJobs = 4096) : m_workerCount(workerCount)
    {
        m_queue.resize(maxJobs);
        for (std::uint32_t i = 0; i < workerCount; ++i)
        {
            m_workers.emplace_back([this, i](std::stop_token stop) { WorkerLoop(stop, i); });
        }
    }

    ~JobSystem()
    {
        for (auto& worker : m_workers)
        {
            worker.request_stop();
        }
        m_wakeWorkers.notify_all();
    }

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    [[nodiscard]] std::uint32_t WorkerCount() const noexcept
    {
        return m_workerCount;
    }

    // [0, count) を grain 個ずつのジョブに分け、function(begin, end, workerIndex) をワーカーで並列に実行する。
    // すべてのジョブが終わるまで戻らない。
    template <class Function>
    void ParallelFor(std::size_t count, std::size_t grain, Function&& function)
    {
        if (count == 0)
        {
            return;
        }
        const std::size_t jobCount = (count + grain - 1) / grain;
        GMEM_ASSERT(jobCount <= m_queue.size(), "ジョブの数が多すぎます");

        // 関数はこの呼び出しが終わるまで生きているので、型を消したポインタで渡す
        auto invoke = [](void* context, std::size_t begin, std::size_t end, std::uint32_t worker) {
            (*static_cast<std::remove_reference_t<Function>*>(context))(begin, end, worker);
        };

        m_remaining.store(static_cast<std::uint32_t>(jobCount), std::memory_order_relaxed);
        {
            std::lock_guard guard(m_mutex);
            for (std::size_t j = 0; j < jobCount; ++j)
            {
                const std::size_t begin = j * grain;
                m_queue[j] = Job{invoke, &function, begin, std::min(begin + grain, count)};
            }
            m_queueHead = 0;
            m_queueTail = jobCount;
        }
        m_wakeWorkers.notify_all();

        // 全部のジョブが終わるのを待つ
        for (std::uint32_t remaining = m_remaining.load(std::memory_order_acquire); remaining != 0;
             remaining = m_remaining.load(std::memory_order_acquire))
        {
            m_remaining.wait(remaining, std::memory_order_acquire);
        }
    }

private:
    struct Job
    {
        void (*invoke)(void*, std::size_t, std::size_t, std::uint32_t) = nullptr;
        void* context = nullptr;
        std::size_t begin = 0;
        std::size_t end = 0;
    };

    void WorkerLoop(const std::stop_token& stop, std::uint32_t workerIndex)
    {
        while (!stop.stop_requested())
        {
            Job job;
            {
                std::unique_lock lock(m_mutex);
                m_wakeWorkers.wait(lock, stop, [this] { return m_queueHead < m_queueTail; });
                if (m_queueHead >= m_queueTail)
                {
                    continue; // 止めるように頼まれた
                }
                job = m_queue[m_queueHead++];
            }
            job.invoke(job.context, job.begin, job.end, workerIndex);
            if (m_remaining.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                m_remaining.notify_all(); // 最後のジョブが終わった
            }
        }
    }

    std::uint32_t m_workerCount;
    std::vector<Job> m_queue;
    std::size_t m_queueHead = 0;
    std::size_t m_queueTail = 0;
    std::mutex m_mutex;
    std::condition_variable_any m_wakeWorkers;
    std::atomic<std::uint32_t> m_remaining{0};
    // 最後に宣言したメンバは最初に壊される。スレッドを止めて join してから、他のメンバを壊す
    std::vector<std::jthread> m_workers;
};

} // namespace gmem
```


- 作るときに、決まった数のワーカー（`std::jthread`）を起動する。ワーカーには 0 から始まる番号がある
- `ParallelFor(count, grain, function)` は、範囲を `grain` 個ずつのジョブに分けてキューに入れ、ワーカーを起こし、全部が終わるまで待つ
- 各ジョブの関数には、範囲と**ワーカーの番号**が渡される

実装のポイントを説明します。

**実行中にメモリを確保しない。** ジョブの入れ物（`m_queue`）は作るときに確保しておきます。関数は `std::function` に入れると内部でメモリを確保することがあるので、関数のオブジェクトへのポインタと、それを呼び出すための関数ポインタ（型を消した呼び出し）だけを渡します。`ParallelFor` は全部のジョブが終わるまで戻らないので、関数のオブジェクトはその間ずっと生きています。

**C++20 のスレッドの道具。** `std::jthread` は、壊れるときに自動で停止を要求して `join` するスレッドです。`std::condition_variable_any` の `wait` に `std::stop_token` を渡すと、停止が要求されたときにも目を覚まします。完了の待ち合わせには、[第17章](chapter17.md)の `std::atomic::wait` / `notify_all` を使っています。

**メンバの壊れる順番。** ワーカーのスレッドは、ミューテックスやキューを使っています。メンバは宣言と逆の順番で壊されるので、`m_workers` を**最後に宣言**して、最初に壊されるようにしています。こうすると、スレッドが止まって `join` されてから、ミューテックスやキューが壊されます。

## 22.2 ワーカーごとのフレームアロケータ

ジョブシステムでは、各ジョブは自分を実行しているワーカーの番号を知っています。そこで、**ワーカーの数だけフレームアロケータを用意**し、各ジョブは自分のワーカーのアロケータだけを使うことにします。

```text
ワーカー 0: [フレームアロケータ 0]  ← ワーカー 0 で動くジョブだけが使う
ワーカー 1: [フレームアロケータ 1]  ← ワーカー 1 で動くジョブだけが使う
...
```

1つのワーカーは同時に1つのジョブしか実行しないので、各アロケータに触るのは常に1つのスレッドだけです。**ロックもアトミック操作も要りません**。[第10章](chapter10.md)の、スレッドセーフでないフレームアロケータをそのまま使えます。

フレームの区切りでは、メインスレッドが全ワーカーのアロケータの `BeginFrame` を呼びます。このとき、すべてのジョブは終わっているので（`ParallelFor` が戻っている）、安全に呼べます。[第19章](chapter19.md)の `AtomicLinearAllocator` では `UserScope` で確かめる必要があった「誰も使っていない」という条件が、ジョブシステムの構造そのものによって保証されているのです。

## 22.3 ジョブの寿命とメモリの寿命を一致させる

ジョブの中で確保するメモリは、寿命によって2種類に分けられます。

| 寿命 | 例 | 使うアロケータ |
|---|---|---|
| **ジョブの間だけ** | 作業用の配列、ソートの一時バッファ | ワーカーごとのスクラッチ（`WorkerScratch`）+ `LinearScope` |
| **次のフレームまで** | ジョブの結果（描画コマンド、カリングの結果）。メインスレッドや描画スレッドが後で読む | ワーカーごとのフレームアロケータ（`PerWorkerFrameAllocator`） |

ジョブの間だけのデータは、[第7章](chapter07.md)の `LinearScope` で、ジョブの終わりに自動的に巻き戻します。結果のデータは、ダブルバッファのフレームアロケータに書き、次のフレームで読んでから、その次のフレームで捨てます。

**メモリの寿命を、ジョブやフレームという処理の単位に合わせる**ことで、個別の解放が一切要らなくなります。これがジョブシステムとアロケータを連携させる最大の利点です。

## 22.4 実装

**`Allocators/include/gmem/PerWorkerAllocators.h`**（新規）

```cpp
#pragma once

#include "gmem/FrameAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/SpinLock.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

inline constexpr std::uint32_t kMaxWorkers = 64;

//------------------------------------------------------------------------------
// PerWorkerFrameAllocator
//   ワーカーごとに独立したフレームアロケータ（第10章）を持つ。
//   各ワーカーは自分のアロケータだけを使うので、同期はまったく要らない。
//   BeginFrame は、どのワーカーも動いていないフレームの区切りで、メインスレッドから呼ぶ。
//------------------------------------------------------------------------------

class PerWorkerFrameAllocator
{
public:
    // 領域を workerCount 個に等分し、それぞれを frameCount 個のバッファのフレームアロケータにする。
    // 全体がコミット済みの領域（Upfront）を渡すこと
    PerWorkerFrameAllocator(ArenaRegion& region, std::uint32_t workerCount, std::uint32_t frameCount = 2) noexcept;

    PerWorkerFrameAllocator(const PerWorkerFrameAllocator&) = delete;
    PerWorkerFrameAllocator& operator=(const PerWorkerFrameAllocator&) = delete;

    // ワーカー worker が使うアロケータ。そのワーカーのスレッドからだけ使うこと
    [[nodiscard]] FrameAllocator& ForWorker(std::uint32_t worker) noexcept
    {
        GMEM_ASSERT(worker < m_workerCount, "ワーカーの番号が範囲外です");
        return m_allocators[worker].value;
    }

    // 全ワーカーのフレームを進める
    void BeginFrame() noexcept;

    // 全ワーカーの中で、1フレームに最も多く使ったバイト数
    [[nodiscard]] std::size_t PeakPerFrame() const noexcept;

    [[nodiscard]] std::uint32_t WorkerCount() const noexcept
    {
        return m_workerCount;
    }

private:
    std::uint32_t m_workerCount = 0;
    std::array<CacheAligned<FrameAllocator>, kMaxWorkers> m_allocators{};
};

//------------------------------------------------------------------------------
// WorkerScratch
//   ワーカーごとの作業用のリニアアロケータ。ジョブの中で LinearScope と組み合わせて、
//   ジョブが終わるまでの一時データに使う。ジョブが終わると、スコープで巻き戻される。
//------------------------------------------------------------------------------

class WorkerScratch
{
public:
    // 領域を workerCount 個に等分する。OnDemand の領域は使えない（各ワーカーの領域が途中から始まるため）
    WorkerScratch(ArenaRegion& region, std::uint32_t workerCount) noexcept;

    WorkerScratch(const WorkerScratch&) = delete;
    WorkerScratch& operator=(const WorkerScratch&) = delete;

    [[nodiscard]] LinearAllocator& ForWorker(std::uint32_t worker) noexcept
    {
        GMEM_ASSERT(worker < m_workerCount, "ワーカーの番号が範囲外です");
        return m_allocators[worker].value;
    }

    // 全ワーカーの中で、最も多く使ったバイト数
    [[nodiscard]] std::size_t PeakUsed() const noexcept;

private:
    std::uint32_t m_workerCount = 0;
    std::array<CacheAligned<LinearAllocator>, kMaxWorkers> m_allocators{};
};

} // namespace gmem
```


**`Allocators/src/PerWorkerAllocators.cpp`**（新規）

```cpp
#include "gmem/PerWorkerAllocators.h"

#include "gmem/MemoryArena.h"

#include <algorithm>

namespace gmem {

namespace {

// 領域を count 個に等分したときの1つ分の大きさ（ページの倍数にそろえる）
std::size_t SliceSize(const ArenaRegion& region, std::uint32_t count) noexcept
{
    return count == 0 ? 0 : AlignDown(region.Size() / count, 4096);
}

bool IsFullyCommitted(const ArenaRegion& region) noexcept
{
    return region.CommittedSize() == region.Size();
}

} // namespace

PerWorkerFrameAllocator::PerWorkerFrameAllocator(ArenaRegion& region, std::uint32_t workerCount,
                                                 std::uint32_t frameCount) noexcept
    : m_workerCount(std::min(workerCount, kMaxWorkers))
{
    GMEM_ASSERT(workerCount <= kMaxWorkers, "ワーカーの数が多すぎます");
    GMEM_ASSERT(IsFullyCommitted(region), "全体がコミット済みの領域（Upfront）を渡すこと");
    if (!IsFullyCommitted(region))
    {
        m_workerCount = 0;
        return;
    }
    // ワーカーごとの領域はページの境界から始まるので、隣のワーカーとキャッシュラインを共有しない
    const std::size_t slice = SliceSize(region, m_workerCount);
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value = FrameAllocator(region.Base() + w * slice, slice, frameCount);
    }
}

void PerWorkerFrameAllocator::BeginFrame() noexcept
{
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value.BeginFrame();
    }
}

std::size_t PerWorkerFrameAllocator::PeakPerFrame() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        peak = std::max(peak, m_allocators[w].value.PeakPerFrame());
    }
    return peak;
}

WorkerScratch::WorkerScratch(ArenaRegion& region, std::uint32_t workerCount) noexcept
    : m_workerCount(std::min(workerCount, kMaxWorkers))
{
    GMEM_ASSERT(workerCount <= kMaxWorkers, "ワーカーの数が多すぎます");
    GMEM_ASSERT(IsFullyCommitted(region), "全体がコミット済みの領域（Upfront）を渡すこと");
    if (!IsFullyCommitted(region))
    {
        m_workerCount = 0;
        return;
    }
    const std::size_t slice = SliceSize(region, m_workerCount);
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value = LinearAllocator(region.Base() + w * slice, slice);
    }
}

std::size_t WorkerScratch::PeakUsed() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        peak = std::max(peak, m_allocators[w].value.PeakUsed());
    }
    return peak;
}

} // namespace gmem
```


どちらのクラスも、[第5章](chapter05.md)の領域をワーカーの数で等分し、ワーカーごとにアロケータを作ります。等分した各部分はページの境界から始めているので、隣のワーカーの領域とキャッシュラインを共有しません。アロケータのオブジェクト自体も `CacheAligned` でキャッシュラインに分けて並べています。ワーカーごとの状態（オフセット）を書き込むたびに、[第17章](chapter17.md)のフォールスシェアリングが起きないようにするためです。

ワーカーごとに領域を分けるので、各ワーカーの予算は「全体 ÷ ワーカーの数」になります。ジョブの割り振りに偏りがあると、あるワーカーだけが予算を使い切る可能性があります。`PeakPerFrame` と `PeakUsed` で、ワーカーの中で最も多く使った量を確かめて、予算を決めます。

## 22.5 テスト

**`Tests/JobAllocatorTests.cpp`**（新規）

```cpp
#include "TestUtil.h"

#include "gmem/JobSystem.h"
#include "gmem/MemoryArena.h"
#include "gmem/PerWorkerAllocators.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

using namespace gmem::literals;

//------------------------------------------------------------------------------
// JobSystem
//------------------------------------------------------------------------------

TEST(JobSystemTest, ParallelForVisitsEveryIndexOnce)
{
    gmem::JobSystem jobs(4);
    std::vector<std::atomic<int>> visits(10'000);
    std::atomic<std::uint32_t> maxWorker{0};

    jobs.ParallelFor(visits.size(), 100, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
        for (std::size_t i = begin; i < end; ++i)
        {
            visits[i].fetch_add(1);
        }
        std::uint32_t seen = maxWorker.load();
        while (worker > seen && !maxWorker.compare_exchange_weak(seen, worker))
        {
        }
    });

    for (const auto& v : visits)
    {
        ASSERT_EQ(v.load(), 1);
    }
    EXPECT_LT(maxWorker.load(), 4u); // ワーカーの番号は 0 〜 3
}

TEST(JobSystemTest, CanRunManyRounds)
{
    gmem::JobSystem jobs(8);
    for (int round = 0; round < 200; ++round)
    {
        std::atomic<std::size_t> sum{0};
        jobs.ParallelFor(1000, 10, [&](std::size_t begin, std::size_t end, std::uint32_t) {
            std::size_t local = 0;
            for (std::size_t i = begin; i < end; ++i)
            {
                local += i;
            }
            sum.fetch_add(local);
        });
        ASSERT_EQ(sum.load(), 1000u * 999u / 2u) << round;
    }
}

//------------------------------------------------------------------------------
// PerWorkerFrameAllocator と WorkerScratch
//------------------------------------------------------------------------------

namespace {

class JobAllocatorTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
        m_frameRegion = *m_arena.CreateRegion({.name = "WorkerFrames", .size = 8_MiB});
        m_scratchRegion = *m_arena.CreateRegion({.name = "WorkerScratch", .size = 4_MiB});
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_frameRegion = nullptr;
    gmem::ArenaRegion* m_scratchRegion = nullptr;
};

} // namespace

TEST_F(JobAllocatorTest, EachWorkerHasItsOwnSlice)
{
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, 4);
    std::set<std::uintptr_t> pages;
    for (std::uint32_t w = 0; w < 4; ++w)
    {
        void* p = frames.ForWorker(w).Allocate(64);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(m_frameRegion->Contains(p));
        pages.insert(gmem::AlignDown(gmem::ToAddress(p), 4096));
    }
    EXPECT_EQ(pages.size(), 4u); // ワーカーごとに別のページから確保される
}

TEST_F(JobAllocatorTest, FrameDataSurvivesOneFrame)
{
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, 2); // ダブルバッファ
    auto* value = static_cast<int*>(frames.ForWorker(1).Allocate(sizeof(int)));
    *value = 7;
    frames.BeginFrame();
    EXPECT_TRUE(frames.ForWorker(1).Owns(value)); // 次のフレームでも読める
    EXPECT_EQ(*value, 7);
    frames.BeginFrame();
    EXPECT_FALSE(frames.ForWorker(1).Owns(value)); // 2フレーム後には捨てられる
}

TEST_F(JobAllocatorTest, JobsWriteResultsThatMainThreadReadsNextFrame)
{
    // 毎フレーム、ジョブが結果をワーカーごとのフレームアロケータに書き、
    // メインスレッドは次のフレームでその結果を読む（ダブルバッファなので、まだ生きている）
    constexpr std::uint32_t kWorkers = 4;
    constexpr std::size_t kItems = 1000;
    gmem::JobSystem jobs(kWorkers);
    gmem::PerWorkerFrameAllocator frames(*m_frameRegion, kWorkers);
    gmem::WorkerScratch scratch(*m_scratchRegion, kWorkers);

    std::vector<const std::uint64_t*> previousResults(kItems, nullptr);
    std::vector<const std::uint64_t*> results(kItems, nullptr);

    for (std::uint64_t frame = 0; frame < 50; ++frame)
    {
        frames.BeginFrame();
        jobs.ParallelFor(kItems, 16, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
            // ジョブの中だけの一時データは、スクラッチをスコープで使う
            gmem::LinearScope scope(scratch.ForWorker(worker));
            auto* temp = static_cast<std::uint64_t*>(scratch.ForWorker(worker).Allocate(256 * sizeof(std::uint64_t)));
            std::iota(temp, temp + 256, frame);

            for (std::size_t i = begin; i < end; ++i)
            {
                // 結果は、次のフレームまで残るフレームのメモリに書く
                auto* out = static_cast<std::uint64_t*>(frames.ForWorker(worker).Allocate(sizeof(std::uint64_t)));
                *out = temp[i % 256] + i;
                results[i] = out;
            }
        });

        // 前のフレームの結果を確かめる
        if (frame > 0)
        {
            for (std::size_t i = 0; i < kItems; ++i)
            {
                ASSERT_EQ(*previousResults[i], (frame - 1) + i % 256 + i) << "frame " << frame << " item " << i;
            }
        }
        previousResults.swap(results);
    }

    // スコープで巻き戻されたので、スクラッチは使い終わると空になっている
    for (std::uint32_t w = 0; w < kWorkers; ++w)
    {
        EXPECT_EQ(scratch.ForWorker(w).Used(), 0u);
    }
    EXPECT_GT(scratch.PeakUsed(), 0u);
}
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -42,18 +42,20 @@
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
+    <ClInclude Include="include\gmem\JobSystem.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\Lock.h" />
     <ClInclude Include="include\gmem\LockFreePool.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
+    <ClInclude Include="include\gmem\PerWorkerAllocators.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
@@ -75,12 +77,13 @@
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
     <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
+    <ClCompile Include="src\PerWorkerAllocators.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\ThreadCachedPool.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -45,12 +45,13 @@
     <ClCompile Include="AtomicLinearAllocatorTests.cpp" />
     <ClCompile Include="BuddyAllocatorTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
+    <ClCompile Include="JobAllocatorTests.cpp" />
     <ClCompile Include="Learning\ConcurrencyTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="LockFreePoolTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
```


`JobsWriteResultsThatMainThreadReadsNextFrame` は、本章の使い方をそのままテストにしたものです。50 フレームにわたって、毎フレーム 1000 個の結果をジョブが並列に書き、メインスレッドは**前のフレームの**結果を読んで正しいかを確かめます。ダブルバッファなので、前のフレームの結果はまだ生きています。ジョブの中の一時データはスクラッチに確保し、`LinearScope` で巻き戻しているので、最後にすべてのスクラッチの使用量が 0 に戻っていることも確かめます。

## 22.6 ベンチマーク

**`Benchmarks/JobAllocatorBenchmarks.cpp`**（新規）

```cpp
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
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -44,12 +44,13 @@
     <ClCompile Include="AtomicLinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
+    <ClCompile Include="JobAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="LockFreePoolBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
```


毎フレーム 256 個のジョブを実行します。各ジョブは、8KB の一時データを確保して使い、32 個の結果（各 64 バイト）を確保して書きます。結果は次のフレームまで残します。

- `MallocJobs`：一時データも結果も `malloc`。前のフレームの結果は、次のフレームの始めに解放する
- `LockedHeapJobs`：一時データも結果も、ロックで守った TLSF
- `PerWorkerJobs`：一時データはワーカーごとのスクラッチ、結果はワーカーごとのフレームアロケータ

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_JobFrame" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

1フレームの時間（中央値、µs）です。

| 方針 | 1 ワーカー | 2 ワーカー | 4 ワーカー | 8 ワーカー |
|---|---|---|---|---|
| `malloc` | 266 | 193 | 156 | 143 |
| ロックで守った TLSF | 317 | 360 | 454 | 664 |
| **ワーカーごとのアロケータ** | **40.4** | **27.2** | **23.6** | **27.5** |

### 結果の読み方

**ワーカーごとのアロケータは、`malloc` の 5〜7 倍速い。** 1 ワーカーでも 40µs と、`malloc`（266µs）の約 6.6 倍です。確保は同期なしのオフセットの加算だけで、解放はスコープの巻き戻しとフレームの切り替えだけだからです。この 40µs の大半は、ジョブの中の一時データへの書き込み（256 × 8KB = 2MB の `memset`）です。

**ロックで守った汎用ヒープは、ワーカーを増やすと遅くなる。** 1 フレームに 8000 回以上の確保がすべて1つのロックを通るので、第18章と同じく、ワーカーを増やすほど奪い合いが激しくなります。

**ワーカーごとのアロケータの伸びが止まるのは、ジョブシステムのせい。** 4 ワーカーから 8 ワーカーで速くならないのは、アロケータではなく、本章の簡単なジョブシステムのキュー（1つのミューテックス）と、全部のジョブの完了を待つ処理のコストが、20µs 程度の短いフレームでは目立つからです。アロケータの部分は、ワーカーの数に関係なく同期がゼロです。

## 22.7 使いどころ

ワーカーごとのアロケータは、ジョブシステムを持つエンジンの、**フレームの一時データの標準的な扱い方**です。

| データ | 方法 |
|---|---|
| ジョブの中だけの作業領域 | `WorkerScratch` + `LinearScope` |
| ジョブが作り、次のフレームでメインスレッドや描画が読むデータ | `PerWorkerFrameAllocator`（ダブルバッファ） |
| ジョブが作り、GPU が数フレーム後に読むデータ | `PerWorkerFrameAllocator`（フレームの先行数 + 1 個のバッファ、[第10章](chapter10.md)） |
| ジョブの数や大きさが極端に偏る | 第19章の `AtomicLinearAllocator` + `LocalBuffer`（共有の領域からチャンク単位で取るので、偏りに強い） |
| ジョブの外にも生き残る、寿命の決まらないデータ | 第21章のスレッドローカルキャッシュや、ロックで守った汎用ヒープ |

## まとめ

- ジョブシステムでは、ワーカーの数が決まっていて、各ジョブは自分のワーカーの番号を知っており、フレームの区切りでは全ワーカーが止まっている
- この性質を使えば、ワーカーごとにアロケータを持たせるだけで、同期のまったくないマルチスレッドのアロケータになる
- ジョブの間だけのデータはワーカーごとのスクラッチとスコープで、次のフレームまで残すデータはワーカーごとのフレームアロケータで扱う。メモリの寿命を処理の単位に合わせると、個別の解放が要らなくなる
- `malloc` の 5〜7 倍速く、ロックで守った汎用ヒープと違ってワーカーを増やしても遅くならなかった
