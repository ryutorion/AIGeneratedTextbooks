#include "BusyLoad.h"

#include "CommandContext.h"
#include "Log.h"

#include <array>
#include <cmath>
#include <deque>
#include <exception>

namespace
{
constexpr UINT GroupCount = 16384; // 1回が数ミリ秒で終わる量
} // namespace

GpuLoad::GpuLoad(const Device& device)
    : device_(device), queue_(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Busy Queue"), work_(device)
{
    thread_ = std::jthread([this](const std::stop_token& stop) { Run(stop); });
}

GpuLoad::~GpuLoad()
{
    thread_.request_stop();
    thread_.join();
    queue_.WaitIdle();
}

void GpuLoad::Run(const std::stop_token& stop)
{
    try
    {
        // 2つを交互に使い、GPUの仕事を途切れさせない。
        std::deque<CommandContext> commands;
        std::array<UINT64, 2> finished{};
        for (std::size_t i = 0; i < finished.size(); ++i)
        {
            commands.emplace_back(device_, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Busy List");
        }
        for (std::size_t i = 0; !stop.stop_requested(); i = (i + 1) % finished.size())
        {
            if (finished[i] > 0)
            {
                queue_.Wait(finished[i]);
                ++completed_;
            }
            work_.Record(commands[i].Begin(), GroupCount);
            finished[i] = queue_.Execute(commands[i].End());
        }
        queue_.WaitIdle(); // commandsを壊す前に待つ
    }
    catch (const std::exception& error)
    {
        queue_.WaitIdle();
        Log("GPUの負荷を続けられません: {}", error.what());
    }
}

CpuLoad::CpuLoad(std::size_t threadCount)
{
    for (std::size_t i = 0; i < threadCount; ++i)
    {
        threads_.emplace_back(
            [](const std::stop_token& stop)
            {
                volatile double value = 1.0;
                while (!stop.stop_requested())
                {
                    value = std::sqrt(value + 1.0);
                }
            });
    }
}
