#include "WorkGraph.h"

#include "Buffer.h"
#include "Log.h"

using Microsoft::WRL::ComPtr;

namespace
{
constexpr const wchar_t* ProgramName = L"Graph";
}

WorkGraph::WorkGraph(const Device& device, ID3D12RootSignature* rootSignature, std::span<const std::byte> library,
                     const wchar_t* name)
{
    const D3D12_DXIL_LIBRARY_DESC shaders{.DXILLibrary = {library.data(), library.size()}};
    const D3D12_GLOBAL_ROOT_SIGNATURE signature{rootSignature};
    const D3D12_WORK_GRAPH_DESC graph{
        .ProgramName = ProgramName,
        .Flags = D3D12_WORK_GRAPH_FLAG_INCLUDE_ALL_AVAILABLE_NODES, // つなぎ方は、HLSLの出力の名前から決まる
    };
    const std::array<D3D12_STATE_SUBOBJECT, 3> parts{{
        {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &shaders},
        {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &signature},
        {D3D12_STATE_SUBOBJECT_TYPE_WORK_GRAPH, &graph},
    }};
    const D3D12_STATE_OBJECT_DESC desc{
        .Type = D3D12_STATE_OBJECT_TYPE_EXECUTABLE,
        .NumSubobjects = static_cast<UINT>(parts.size()),
        .pSubobjects = parts.data(),
    };
    device.Check(device.Get()->CreateStateObject(&desc, IID_PPV_ARGS(&pipeline_)), "ID3D12Device::CreateStateObject");
    device.Check(pipeline_->SetName(name), "ID3D12StateObject::SetName");

    ComPtr<ID3D12StateObjectProperties1> properties;
    device.Check(pipeline_.As(&properties), "ID3D12StateObject::QueryInterface");
    program_ = properties->GetProgramIdentifier(ProgramName);

    ComPtr<ID3D12WorkGraphProperties> graphProperties;
    device.Check(pipeline_.As(&graphProperties), "ID3D12StateObject::QueryInterface");
    D3D12_WORK_GRAPH_MEMORY_REQUIREMENTS memory{};
    graphProperties->GetWorkGraphMemoryRequirements(graphProperties->GetWorkGraphIndex(ProgramName), &memory);
    Log("ワークグラフ  : ノード{}個、作業場所は最小{:.1f}KB、最大{:.1f}KB",
        graphProperties->GetNumNodes(graphProperties->GetWorkGraphIndex(ProgramName)),
        static_cast<double>(memory.MinSizeInBytes) / 1024.0, static_cast<double>(memory.MaxSizeInBytes) / 1024.0);
    if (memory.MaxSizeInBytes > 0)
    {
        for (Slot& slot : slots_)
        {
            slot.memory = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, memory.MaxSizeInBytes, L"Work Graph Memory",
                                       D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        }
    }
}

void WorkGraph::Run(ID3D12GraphicsCommandList10* list, UINT slot, std::span<const std::byte> record)
{
    Slot& used = slots_[slot];
    D3D12_SET_PROGRAM_DESC program{.Type = D3D12_PROGRAM_TYPE_WORK_GRAPH};
    program.WorkGraph = {
        .ProgramIdentifier = program_,
        .Flags = used.isReady ? D3D12_SET_WORK_GRAPH_FLAG_NONE : D3D12_SET_WORK_GRAPH_FLAG_INITIALIZE,
    };
    if (used.memory)
    {
        program.WorkGraph.BackingMemory = {used.memory->GetGPUVirtualAddress(), used.memory->GetDesc().Width};
    }
    list->SetProgram(&program);
    used.isReady = true;

    const D3D12_DISPATCH_GRAPH_DESC work{
        .Mode = D3D12_DISPATCH_MODE_NODE_CPU_INPUT,
        .NodeCPUInput = {.NumRecords = 1, .pRecords = record.data(), .RecordStrideInBytes = record.size()},
    };
    list->DispatchGraph(&work); // recordの中身は、ここで写される
}
