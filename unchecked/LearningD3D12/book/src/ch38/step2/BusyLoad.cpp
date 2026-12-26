#include "BusyLoad.h"

#include "Buffer.h"
#include "CommandContext.h"
#include "Log.h"
#include "Pipeline.h"
#include "Shader.h"

#include <array>
#include <cmath>
#include <deque>
#include <exception>

namespace
{
constexpr UINT GroupCount = 16384; // 1回が数ミリ秒で終わる量
} // namespace

GpuLoad::GpuLoad(const Device& device)
    : device_(device), queue_(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Busy Queue"),
      result_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 256, L"Busy Result", D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
{
    const D3D12_ROOT_PARAMETER1 output{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
        .Descriptor = {.ShaderRegister = 0}, // register(u0)
    };
    rootSignature_ = CreateRootSignature(device, {.NumParameters = 1, .pParameters = &output}, L"Busy Root Signature");
    pipeline_ = CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BusyWork.cso"), L"Busy PSO");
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
            ID3D12GraphicsCommandList10* list = commands[i].Begin();
            list->SetComputeRootSignature(rootSignature_.Get());
            list->SetPipelineState(pipeline_.Get());
            list->SetComputeRootUnorderedAccessView(0, result_->GetGPUVirtualAddress());
            list->Dispatch(GroupCount, 1, 1);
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
