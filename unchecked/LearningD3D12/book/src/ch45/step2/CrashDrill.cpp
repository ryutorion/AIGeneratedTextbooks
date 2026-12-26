#include "CrashDrill.h"

#include "Barrier.h"
#include "Buffer.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "DrillGate.h"
#include "Log.h"
#include "Markers.h"
#include "Pipeline.h"
#include "Shader.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT ResultCount = 64;

// 演習で使う道具一式。
class DrillStage
{
public:
    explicit DrillStage(const Device& device)
        : device_(device), queue_(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Drill Queue"),
          commands_(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Drill List"),
          result_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, ResultCount * sizeof(UINT), L"Drill Result",
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)),
          visited_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, ResultCount * sizeof(UINT), L"Drill Visited",
                                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
    {
        const std::array parameters{
            D3D12_ROOT_PARAMETER1{
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
                .Constants = {.ShaderRegister = 0, .Num32BitValues = 1}, // register(b0)
            },
            D3D12_ROOT_PARAMETER1{
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
                .Descriptor = {.ShaderRegister = 0}, // register(u0)
            },
            D3D12_ROOT_PARAMETER1{
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
                .Descriptor = {.ShaderRegister = 1}, // register(u1)
            },
        };
        rootSignature_ = CreateRootSignature(
            device, {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()},
            L"Drill Root Signature");
    }

    ComPtr<ID3D12PipelineState> CreatePipeline(std::wstring_view shader, const wchar_t* name) const
    {
        return CreateComputePipeline(device_, rootSignature_.Get(), LoadShader(shader), name);
    }

    // recordで命令を記録し、送って、終わるのを待つ。GPUが止まれば、手がかりを記録してから例外を投げる。
    template <typename Record>
    void Run(Record&& record)
    {
        ID3D12GraphicsCommandList10* list = commands_.Begin();
        list->SetComputeRootSignature(rootSignature_.Get());
        list->SetComputeRootUnorderedAccessView(1, result_->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(2, visited_->GetGPUVirtualAddress());
        record(list);
        const UINT64 finished = queue_.Execute(commands_.End());
        Log("演習          : GPUへ送りました");
        queue_.Wait(finished);
        Log("演習          : 止まらずに終わりました");
    }

    ID3D12Resource* Result() const { return result_.Get(); }

private:
    const Device& device_;
    CommandQueue queue_;
    CommandContext commands_;
    ComPtr<ID3D12Resource> result_;
    ComPtr<ID3D12Resource> visited_;
    ComPtr<ID3D12RootSignature> rootSignature_;
};

// シェーダーに渡した値のせいで、ループが終わらない。
void DrillLoop(const Device& device, bool safe)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> pipeline = stage.CreatePipeline(L"DrillLoop.cso", L"Drill Loop PSO");
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: 終わらないループ");
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRoot32BitConstant(0, safe ? 1 : 0, 0); // 0なら、終わらない
            list->Dispatch(1, 1, 1);
        });
}

// 前のシェーダーが書いたデータのせいで、正しいシェーダーが終わらない。
void DrillList(const Device& device, bool safe)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> link = stage.CreatePipeline(L"DrillLink.cso", L"Drill Link PSO");
    const ComPtr<ID3D12PipelineState> walk = stage.CreatePipeline(L"DrillWalk.cso", L"Drill Walk PSO");
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            {
                PIXScopedEvent(list, PIX_COLOR(80, 160, 255), L"演習: 節をつなぐ");
                list->SetPipelineState(link.Get());
                list->SetComputeRoot32BitConstant(0, safe ? UINT_MAX : 0, 0); // 0なら、最後の節が先頭へ戻る
                list->Dispatch(1, 1, 1);
            }
            BufferBarrier(list, stage.Result(), ComputeWrite, ComputeWrite);
            {
                PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: 節をたどる");
                list->SetPipelineState(walk.Get());
                list->Dispatch(1, 1, 1);
            }
        });
}

struct Drill
{
    std::string_view name;
    void (*run)(const Device& device, bool safe);
};

constexpr std::array Drills{
    Drill{"loop", DrillLoop},
    Drill{"list", DrillList},
};
} // namespace

void RunCrashDrill(const Device& device, std::span<const std::string_view> arguments)
{
    const auto found = arguments.size() < 2 ? Drills.end() : std::ranges::find(Drills, arguments[1], &Drill::name);
    if (found == Drills.end())
    {
        Log("使い方        : Renderer.exe drill 種類 [safe]");
        for (const Drill& drill : Drills)
        {
            Log("  種類        : {}", drill.name);
        }
        return;
    }
    const bool safe = std::ranges::contains(arguments, "safe");
    Log("演習          : {} ({})", found->name, safe ? "止まらない値" : "GPUを止める");
    if (safe || ConfirmGpuHang())
    {
        found->run(device, safe);
    }
}
