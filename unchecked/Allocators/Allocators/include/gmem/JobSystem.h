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
