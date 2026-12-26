#pragma once

#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// 仕事を手分けする、待機中のスレッドの集まり。スレッドは最初に作り、使い回す。
class WorkerPool
{
public:
    // threadCountは、呼び出し側とは別に作るスレッドの数。0なら、呼び出し側だけで進める。
    explicit WorkerPool(std::size_t threadCount);
    ~WorkerPool();

    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;

    // job(0)からjob(count - 1)までを手分けして実行し、すべて終わるまで待つ。順番は決まっていない。
    // jobが例外を投げたら、残りも終えてから、最初の1つを投げ直す。
    void Run(std::size_t count, const std::function<void(std::size_t)>& job);

private:
    // 残りの仕事を、なくなるまで取って実行する。lockは、mutex_を持った状態で渡す。
    void Work(std::unique_lock<std::mutex>& lock);

    std::mutex mutex_; // 以下のすべてを守る
    std::condition_variable started_;
    std::condition_variable finished_;
    const std::function<void(std::size_t)>* job_ = nullptr;
    std::size_t next_ = 0;
    std::size_t count_ = 0;
    std::size_t running_ = 0; // 実行中の仕事の数
    std::exception_ptr error_;
    bool stopping_ = false;

    std::vector<std::jthread> threads_; // 最後に宣言し、上の値より先に終わらせる
};
