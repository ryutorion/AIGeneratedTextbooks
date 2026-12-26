#include "PipelineBuilder.h"

#include <format>
#include <utility>

PipelineBuilder::PipelineBuilder(std::size_t threadCount)
{
    for (std::size_t i = 0; i < threadCount; ++i)
    {
        threads_.emplace_back(
            [this, i](std::stop_token stop)
            {
                SetThreadDescription(GetCurrentThread(), std::format(L"Pipeline Builder {}", i + 1).c_str());
                // 描画のスレッドとCPUを取り合ったら、譲る。
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                Work(stop);
            });
    }
}

std::future<PipelineBuilder::Pipeline> PipelineBuilder::Request(std::function<Pipeline()> create)
{
    std::packaged_task<Pipeline()> task(std::move(create));
    std::future<Pipeline> result = task.get_future();
    {
        const std::scoped_lock lock(mutex_);
        requests_.push(std::move(task));
    }
    added_.notify_one();
    return result;
}

void PipelineBuilder::Work(std::stop_token stop)
{
    while (true)
    {
        std::packaged_task<Pipeline()> task;
        {
            std::unique_lock lock(mutex_);
            if (!added_.wait(lock, stop, [this] { return !requests_.empty(); }))
            {
                return; // 終わりの合図
            }
            task = std::move(requests_.front());
            requests_.pop();
        }
        task();
    }
}
