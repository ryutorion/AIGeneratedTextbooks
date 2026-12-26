#include "WorkerPool.h"

#include <windows.h>

#include <format>
#include <utility>

WorkerPool::WorkerPool(std::size_t threadCount)
{
    for (std::size_t i = 0; i < threadCount; ++i)
    {
        threads_.emplace_back(
            [this, i]
            {
                // 計測ツールで見分けるための名前。付けられなくても、動きは変わらない。
                SetThreadDescription(GetCurrentThread(), std::format(L"Worker {}", i + 1).c_str());
                std::unique_lock lock(mutex_);
                while (true)
                {
                    started_.wait(lock, [this] { return stopping_ || next_ < count_; });
                    if (stopping_)
                    {
                        return;
                    }
                    Work(lock);
                }
            });
    }
}

WorkerPool::~WorkerPool()
{
    {
        const std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    started_.notify_all();
}

void WorkerPool::Run(std::size_t count, const std::function<void(std::size_t)>& job)
{
    std::unique_lock lock(mutex_);
    job_ = &job;
    next_ = 0;
    count_ = count;
    started_.notify_all();

    Work(lock); // 呼び出し側も働く
    finished_.wait(lock, [this] { return running_ == 0; });
    if (const std::exception_ptr error = std::exchange(error_, nullptr))
    {
        std::rethrow_exception(error);
    }
}

void WorkerPool::Work(std::unique_lock<std::mutex>& lock)
{
    while (next_ < count_)
    {
        const std::size_t index = next_++;
        ++running_;
        lock.unlock(); // 仕事の間は、ほかのスレッドが次を取れるようにする
        std::exception_ptr error;
        try
        {
            (*job_)(index);
        }
        catch (...)
        {
            error = std::current_exception();
        }
        lock.lock();
        if (error && !error_)
        {
            error_ = error;
        }
        if (--running_ == 0 && next_ == count_)
        {
            finished_.notify_all();
        }
    }
}
