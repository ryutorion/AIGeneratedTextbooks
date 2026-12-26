#pragma once

#include "BusyWork.h"
#include "CommandQueue.h"
#include "Device.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

// 生きている間、GPUを短い計算で埋め続ける。ゲームの描画の代わり。
class GpuLoad
{
public:
    explicit GpuLoad(const Device& device);
    ~GpuLoad();

    GpuLoad(const GpuLoad&) = delete;
    GpuLoad& operator=(const GpuLoad&) = delete;

    // 始めてから終えた計算の回数。2回読んで差を取れば、GPUの進み具合が分かる。
    std::uint64_t Completed() const { return completed_; }

private:
    void Run(const std::stop_token& stop);

    const Device& device_;
    CommandQueue queue_;
    BusyWork work_;
    std::atomic<std::uint64_t> completed_ = 0;
    std::jthread thread_;
};

// 生きている間、threadCount本のスレッドで、CPUを計算で埋め続ける。
class CpuLoad
{
public:
    explicit CpuLoad(std::size_t threadCount);

private:
    std::vector<std::jthread> threads_;
};
