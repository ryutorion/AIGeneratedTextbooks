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
            D3D12_ROOT_PARAMETER1{
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
                .Descriptor = {.ShaderRegister = 0}, // register(t0)
            },
        };
        rootSignature_ = CreateRootSignature(
            device, {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()},
            L"Drill Root Signature");
    }

    ComPtr<ID3D12PipelineState> CreatePipeline(std::wstring_view shader, const wchar_t* name,
                                               D3D12_PIPELINE_STATE_FLAGS flags = D3D12_PIPELINE_STATE_FLAG_NONE) const
    {
        return CreateComputePipeline(device_, rootSignature_.Get(), LoadShader(shader), name, flags);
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

// シェーダーが、自分でおかしいと気付いて止まる。
void DrillBreak(const Device& device, bool safe)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> pipeline = stage.CreatePipeline(
        L"DrillBreak.cso", L"Drill Break PSO", D3D12_PIPELINE_STATE_FLAG_DEBUG_BREAK_ALWAYS_BREAK);
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: DebugBreak");
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRoot32BitConstant(0, safe ? 64 : 40, 0); // 40なら、40番以降が止まる
            list->Dispatch(1, 1, 1);
        });
}

bool AlwaysSupported(const DeviceFeatures&)
{
    return true;
}

bool SupportsDebugBreak(const DeviceFeatures& features)
{
    return features.shaderModel >= D3D_SHADER_MODEL_6_10 && features.debugBreakHalt;
}

// 使う番地の範囲を、ログに残す。止まった番地と見比べるため。
void LogAddress(ID3D12Resource* buffer, std::string_view name)
{
    const D3D12_GPU_VIRTUAL_ADDRESS begin = buffer->GetGPUVirtualAddress();
    Log("番地          : {} 0x{:X}〜0x{:X}", name, begin, begin + buffer->GetDesc().Width - 1);
}

// GPUが読む前に、バッファーを解放してしまう。
void DrillFreed(const Device& device, bool safe)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> pipeline = stage.CreatePipeline(L"DrillRead.cso", L"Drill Read PSO");
    ComPtr<ID3D12Resource> source =
        CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 16 * 1024 * 1024, L"Drill Freed Buffer");
    LogAddress(source.Get(), "Drill Freed Buffer");
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: 解放した番地を読む");
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRootShaderResourceView(3, source->GetGPUVirtualAddress());
            list->Dispatch(1, 1, 1);
            if (!safe)
            {
                source.Reset(); // まだ送ってもいないのに、解放する
            }
        });
}

struct Drill
{
    std::string_view name;
    void (*run)(const Device& device, bool safe);
    bool (*supported)(const DeviceFeatures& features);
};

constexpr std::array Drills{
    Drill{"loop", DrillLoop, AlwaysSupported},
    Drill{"list", DrillList, AlwaysSupported},
    Drill{"break", DrillBreak, SupportsDebugBreak},
    Drill{"freed", DrillFreed, AlwaysSupported},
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
    if (!found->supported(device.Features()))
    {
        Log("演習          : {}は、このGPUかドライバーでは使えません", found->name);
        return;
    }
    const bool safe = std::ranges::contains(arguments, "safe");
    Log("演習          : {} ({})", found->name, safe ? "止まらない値" : "GPUを止める");
    if (safe || ConfirmGpuHang())
    {
        found->run(device, safe);
    }
}
