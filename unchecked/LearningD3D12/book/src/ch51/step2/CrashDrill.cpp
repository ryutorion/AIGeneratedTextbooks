#include "CrashDrill.h"

#include "Aftermath.h"
#include "Barrier.h"
#include "Buffer.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "DrillGate.h"
#include "Log.h"
#include "Markers.h"
#include "Pipeline.h"
#include "Shader.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstring>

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
        // 番号の上限を決めない表。並んでいるすべてのディスクリプタが有効とは限らないので、VOLATILEにする。
        const D3D12_DESCRIPTOR_RANGE1 table{
            .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
            .NumDescriptors = UINT_MAX,
            .BaseShaderRegister = 0,
            .RegisterSpace = 1, // register(t0, space1)
            .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE,
        };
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
            D3D12_ROOT_PARAMETER1{
                .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &table},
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

    // Runの後に呼ぶ。シェーダーがResultに書いた値を、CPUへ写して返す。
    std::array<UINT, ResultCount> ReadResult()
    {
        const ComPtr<ID3D12Resource> readback =
            CreateBuffer(device_, D3D12_HEAP_TYPE_READBACK, ResultCount * sizeof(UINT), L"Drill Readback");
        commands_.Begin()->CopyResource(readback.Get(), result_.Get());
        queue_.Wait(queue_.Execute(commands_.End()));

        std::array<UINT, ResultCount> values{};
        void* data = nullptr;
        device_.Check(readback->Map(0, nullptr, &data), "ID3D12Resource::Map");
        std::memcpy(values.data(), data, sizeof(values));
        const D3D12_RANGE nothingWritten{};
        readback->Unmap(0, &nothingWritten);
        return values;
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
            MarkForAftermath(list, "演習: 終わらないループ");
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
                MarkForAftermath(list, "演習: 節をつなぐ");
                list->SetPipelineState(link.Get());
                list->SetComputeRoot32BitConstant(0, safe ? UINT_MAX : 0, 0); // 0なら、最後の節が先頭へ戻る
                list->Dispatch(1, 1, 1);
            }
            BufferBarrier(list, stage.Result(), ComputeWrite, ComputeWrite);
            {
                PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: 節をたどる");
                MarkForAftermath(list, "演習: 節をたどる");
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
            MarkForAftermath(list, "演習: DebugBreak");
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
            MarkForAftermath(list, "演習: 解放した番地を読む");
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRootShaderResourceView(3, source->GetGPUVirtualAddress());
            list->Dispatch(1, 1, 1);
            if (!safe)
            {
                source.Reset(); // まだ送ってもいないのに、解放する
            }
        });
}

// バッファーを、番号で読めるようにする。
void DescribeBuffer(const Device& device, ID3D12Resource* buffer, D3D12_CPU_DESCRIPTOR_HANDLE destination)
{
    const D3D12_SHADER_RESOURCE_VIEW_DESC desc{
        .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Buffer = {.NumElements = static_cast<UINT>(buffer->GetDesc().Width / sizeof(UINT)),
                   .StructureByteStride = sizeof(UINT)},
    };
    device.Get()->CreateShaderResourceView(buffer, &desc, destination);
}

// ヒープの終わりより、ずっと先の番号を使う。
void DrillDescriptor(const Device& device, bool safe)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> pipeline = stage.CreatePipeline(L"DrillTable.cso", L"Drill Table PSO");
    const ComPtr<ID3D12Resource> source =
        CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 64 * 1024, L"Drill Source Buffer");
    DescriptorHeap heap(device);
    const DescriptorRange descriptor = heap.Allocate();
    DescribeBuffer(device, source.Get(), descriptor.Cpu());
    const UINT index = safe ? 0 : DescriptorHeap::Capacity + 500'000;
    Log("番号          : {} (ヒープは0〜{})", index, DescriptorHeap::Capacity - 1);
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            PIXScopedEvent(list, PIX_COLOR(255, 80, 80), L"演習: 範囲外のディスクリプタ");
            MarkForAftermath(list, "演習: 範囲外のディスクリプタ");
            ID3D12DescriptorHeap* heaps[] = {heap.Get()};
            list->SetDescriptorHeaps(1, heaps);
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRoot32BitConstant(0, index, 0);
            list->SetComputeRootDescriptorTable(4, descriptor.Gpu());
            list->Dispatch(1, 1, 1);
        });
}

// 要素の番号だけが範囲外。ディスクリプタが大きさを知っているので、GPUは止まらない。
void DrillRange(const Device& device, bool)
{
    DrillStage stage(device);
    const ComPtr<ID3D12PipelineState> pipeline = stage.CreatePipeline(L"DrillRange.cso", L"Drill Range PSO");
    const ComPtr<ID3D12Resource> source =
        CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 64 * 1024, L"Drill Source Buffer");
    DescriptorHeap heap(device);
    const DescriptorRange descriptor = heap.Allocate();
    DescribeBuffer(device, source.Get(), descriptor.Cpu());
    stage.Run(
        [&](ID3D12GraphicsCommandList10* list)
        {
            PIXScopedEvent(list, PIX_COLOR(255, 200, 80), L"演習: 範囲外の要素");
            MarkForAftermath(list, "演習: 範囲外の要素");
            ID3D12DescriptorHeap* heaps[] = {heap.Get()};
            list->SetDescriptorHeaps(1, heaps);
            list->SetPipelineState(pipeline.Get());
            list->SetComputeRoot32BitConstant(0, 1'000'000, 0); // 要素は16,384個しかない
            list->SetComputeRootDescriptorTable(4, descriptor.Gpu());
            list->Dispatch(1, 1, 1);
        });
    const std::array<UINT, ResultCount> values = stage.ReadResult();
    Log("読めた値+1    : 最小 {}、最大 {}", std::ranges::min(values), std::ranges::max(values));
}

struct Drill
{
    std::string_view name;
    void (*run)(const Device& device, bool safe);
    bool (*supported)(const DeviceFeatures& features);
    bool stopsGpu = true; // falseなら、確認なしで動かしてよい
};

constexpr std::array Drills{
    Drill{"loop", DrillLoop, AlwaysSupported},
    Drill{"list", DrillList, AlwaysSupported},
    Drill{"break", DrillBreak, SupportsDebugBreak},
    Drill{"freed", DrillFreed, AlwaysSupported},
    Drill{"descriptor", DrillDescriptor, AlwaysSupported},
    Drill{"range", DrillRange, AlwaysSupported, false},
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
    const bool safe = !found->stopsGpu || std::ranges::contains(arguments, "safe");
    Log("演習          : {} ({})", found->name, safe ? "止まらない値" : "GPUを止める");
    if (safe || ConfirmGpuHang())
    {
        found->run(device, safe);
    }
}
