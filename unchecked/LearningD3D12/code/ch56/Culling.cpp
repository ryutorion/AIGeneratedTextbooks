#include "Culling.h"

#include "Barrier.h"
#include "Buffer.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 64; // Cull.hlslのnumthreadsと同じ

// 1つの描画。Cull.hlslのDrawCommandと、同じ順に並べる。
struct DrawCommand
{
    UINT object; // ルート定数へ
    union
    {
        D3D12_DRAW_INDEXED_ARGUMENTS draw;
        D3D12_DISPATCH_MESH_ARGUMENTS dispatch; // Dispatchの引数も、同じ形。残りの8バイトは使わない
    };
};
static_assert(sizeof(DrawCommand) == 24);

// 一覧に入るメッシュレットの数と、1行の長さ。MeshletList.hlsliと同じ。
constexpr UINT MaxListed = 262144;
constexpr UINT ListRow = 256;
static_assert(MaxListed / ListRow <= 65535); // DispatchMeshの、1つの向きの上限
constexpr UINT64 ListedSize = 2 * sizeof(UINT);

// 一覧の数。MeshletList.hlsliのListStateと、同じ順に並べる。
struct ListState
{
    UINT count = 0;
    D3D12_DISPATCH_MESH_ARGUMENTS dispatch{ListRow, 0, 1};
};
static_assert(sizeof(ListState) == 4 * sizeof(UINT));

// Cull.hlslのCullConstantsと、同じ順に並べる。
struct CullConstants
{
    UINT objectCount;
    UINT pass;
    UINT hidesOccluded;
    UINT firstLevel;
    UINT pyramidWidth;
    UINT pyramidHeight;
    UINT levelCount;
    UINT usesMeshlets;
};

// ルート引数の番号。
enum Parameter : UINT
{
    ConstantsParameter,
    FrameParameter,
    ObjectsParameter,
    MeshesParameter,
    MeshletsParameter,
    ArgumentsParameter,
    CountParameter,
    SeenParameter,
    ListParameter,
    ListStateParameter,
    ObjectParameter, // 調べる物の番号。ExecuteIndirectが書き換える
    ParameterCount,
};

ComPtr<ID3D12RootSignature> CreateCullRootSignature(const Device& device)
{
    std::array<D3D12_ROOT_PARAMETER1, ParameterCount> parameters{};
    parameters[ConstantsParameter] = {
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.ShaderRegister = 2, .Num32BitValues = sizeof(CullConstants) / sizeof(UINT)}, // register(b2)
    };
    parameters[FrameParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 1}};
    parameters[ObjectsParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 1}};
    parameters[MeshesParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 3}};
    parameters[MeshletsParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 4}};
    parameters[ArgumentsParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0}};
    parameters[CountParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 1}};
    parameters[SeenParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 2}};
    parameters[ListParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 3}};
    parameters[ListStateParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 4}};
    parameters[ObjectParameter] = {
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.ShaderRegister = 0, .Num32BitValues = 1}, // register(b0)
    };
    return CreateRootSignature(device,
                               {.NumParameters = ParameterCount,
                                .pParameters = parameters.data(),
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
                               L"Cull Root Signature");
}

// DrawCommandを、GPUにどう読ませるか。typeは、unionのどちらを使うか。
// parameterは、先頭の番号を入れるルート引数。
ComPtr<ID3D12CommandSignature> CreateSignature(const Device& device, ID3D12RootSignature* rootSignature, UINT parameter,
                                               D3D12_INDIRECT_ARGUMENT_TYPE type, const wchar_t* name)
{
    const std::array<D3D12_INDIRECT_ARGUMENT_DESC, 2> arguments{{
        {
            .Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT,
            .Constant = {.RootParameterIndex = parameter, .Num32BitValuesToSet = 1},
        },
        {.Type = type}, // 描く命令は、必ず最後
    }};
    const D3D12_COMMAND_SIGNATURE_DESC desc{
        .ByteStride = sizeof(DrawCommand),
        .NumArgumentDescs = static_cast<UINT>(arguments.size()),
        .pArgumentDescs = arguments.data(),
    };
    ComPtr<ID3D12CommandSignature> signature;
    device.Check(device.Get()->CreateCommandSignature(&desc, rootSignature, IID_PPV_ARGS(&signature)),
                 "CreateCommandSignature");
    device.Check(signature->SetName(name), "ID3D12CommandSignature::SetName");
    return signature;
}

// 一覧を描く命令。ルート引数は変えないので、引数だけでよい。
ComPtr<ID3D12CommandSignature> CreateListSignature(const Device& device)
{
    constexpr D3D12_INDIRECT_ARGUMENT_DESC argument{.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH};
    const D3D12_COMMAND_SIGNATURE_DESC desc{
        .ByteStride = sizeof(D3D12_DISPATCH_MESH_ARGUMENTS), .NumArgumentDescs = 1, .pArgumentDescs = &argument};
    ComPtr<ID3D12CommandSignature> signature;
    device.Check(device.Get()->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&signature)),
                 "CreateCommandSignature");
    device.Check(signature->SetName(L"Meshlet List Signature"), "ID3D12CommandSignature::SetName");
    return signature;
}
} // namespace

Culling::Culling(const Device& device, const MeshRenderer& meshes)
    : rootSignature_(CreateCullRootSignature(device)),
      pipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"Cull.cso"), L"Cull PSO")),
      meshletPipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"SelectMeshlets.cso"),
                                             L"Select Meshlets PSO")),
      drawSignature_(CreateSignature(device, meshes.RootSignature(), MeshRenderer::DrawParameter,
                                     D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, L"Draw Signature")),
      meshSignature_(CreateSignature(device, meshes.RootSignature(), MeshRenderer::DrawParameter,
                                     D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH, L"Dispatch Mesh Signature")),
      dispatchSignature_(CreateSignature(device, rootSignature_.Get(), ObjectParameter,
                                         D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH, L"Dispatch Signature")),
      listSignature_(CreateListSignature(device))
{
    if (device.Features().workGraphs)
    {
        graph_.emplace(device, rootSignature_.Get(), LoadShader(L"CullGraph.cso"), L"Cull Graph");
    }
    for (Commands& commands : commands_)
    {
        commands.arguments = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(DrawCommand) * UINT64{MaxObjects},
                                          L"Draw Commands", D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        commands.count = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(UINT), L"Draw Count",
                                      D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        commands.list = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, ListedSize * MaxListed, L"Meshlet List",
                                     D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        commands.listState = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(ListState), L"Meshlet List State",
                                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    }
    seen_ = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(UINT) * UINT64{MaxObjects}, L"Seen Objects",
                         D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); // 中身は0から始まる
    readback_ = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, 2 * sizeof(UINT) * PassCount * FrameRing::Count,
                             L"Draw Count Readback");
    void* data = nullptr;
    device.Check(readback_->Map(0, nullptr, &data), "ID3D12Resource::Map");
    results_ = static_cast<const UINT*>(data);
}

void Culling::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    const std::span results(results_ + std::size_t{2} * PassCount * frame_, std::size_t{2} * PassCount);
    std::ranges::copy(results.first(PassCount), counts_.begin()); // 前半が物、後半がメッシュレット
    std::ranges::copy(results.last(PassCount), listCounts_.begin());
}

void Culling::Reset(ID3D12GraphicsCommandList7* list, const Commands& commands)
{
    constexpr ListState empty;
    const D3D12_GPU_VIRTUAL_ADDRESS state = commands.listState->GetGPUVirtualAddress();
    const std::array<D3D12_WRITEBUFFERIMMEDIATE_PARAMETER, 5> values{{
        {commands.count->GetGPUVirtualAddress(), 0},
        {state, empty.count},
        {state + sizeof(UINT), empty.dispatch.ThreadGroupCountX},
        {state + sizeof(UINT) * 2, empty.dispatch.ThreadGroupCountY},
        {state + sizeof(UINT) * 3, empty.dispatch.ThreadGroupCountZ},
    }};
    list->WriteBufferImmediate(static_cast<UINT>(values.size()), values.data(), nullptr);
    BufferBarrier(list, commands.count.Get(), CopyDestination, ComputeWrite);
    BufferBarrier(list, commands.listState.Get(), CopyDestination, ComputeWrite);
}

void Culling::Select(ID3D12GraphicsCommandList10* list, Pass pass, const Input& input)
{
    if (input.objectCount > MaxObjects)
    {
        throw std::runtime_error("Culling: 物の数が、命令の置き場所を超えました");
    }
    const Commands& commands = commands_[pass];
    Reset(list, commands);

    CullConstants constants{.objectCount = input.objectCount, .pass = pass,
                            .usesMeshlets = input.path == GeometryPath::Vertex ? 0u : 1u};
    if (input.pyramid)
    {
        constants.hidesOccluded = 1;
        constants.firstLevel = input.pyramid->FirstLevel();
        constants.pyramidWidth = input.pyramid->Width();
        constants.pyramidHeight = input.pyramid->Height();
        constants.levelCount = input.pyramid->LevelCount();
    }
    list->SetComputeRootSignature(rootSignature_.Get());
    list->SetComputeRoot32BitConstants(ConstantsParameter, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->SetComputeRootConstantBufferView(FrameParameter, input.frame);
    list->SetComputeRootShaderResourceView(ObjectsParameter, input.objects);
    list->SetComputeRootShaderResourceView(MeshesParameter, input.meshes);
    list->SetComputeRootShaderResourceView(MeshletsParameter, input.meshlets);
    list->SetComputeRootUnorderedAccessView(ArgumentsParameter, commands.arguments->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(CountParameter, commands.count->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(SeenParameter, seen_->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(ListParameter, commands.list->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(ListStateParameter, commands.listState->GetGPUVirtualAddress());

    const UINT groups = (input.objectCount + GroupSize - 1) / GroupSize;
    const bool usesGraph = input.path == GeometryPath::Graph;
    if (usesGraph)
    {
        // 物を選び、メッシュレットを選ぶ所まで、GPUが続けて行う。
        graph_->Run(list, pass == First ? 0 : 1, std::as_bytes(std::span(&groups, 1)));
    }
    else
    {
        // 1. 物を選び、命令を書く。
        list->SetPipelineState(pipeline_.Get());
        list->Dispatch(groups, 1, 1);
    }

    if (pass == First)
    {
        BufferBarrier(list, seen_.Get(), ComputeWrite, ComputeWrite); // Secondが書き換えるのは、読み終わってから
    }
    // 書き終わってから、命令として読ませる。
    BufferBarrier(list, commands.arguments.Get(), ComputeWrite, IndirectArgument);
    BufferBarrier(list, commands.count.Get(), ComputeWrite, IndirectArgument);

    // 2. 選んだ物ごとに、メッシュレットを調べる。グループの数は、物によって違う。
    if (input.path == GeometryPath::List)
    {
        list->SetPipelineState(meshletPipeline_.Get());
        list->ExecuteIndirect(dispatchSignature_.Get(), MaxObjects, commands.arguments.Get(), 0, commands.count.Get(), 0);
    }
    if (UsesList(input.path))
    {
        BufferBarrier(list, commands.list.Get(), ComputeWrite, MeshletListRead);
    }
    BufferBarrier(list, commands.listState.Get(), ComputeWrite, MeshletListRead);
}

void Culling::Draw(ID3D12GraphicsCommandList* list, Pass pass, GeometryPath path) const
{
    const Commands& commands = commands_[pass];
    if (UsesList(path))
    {
        MeshRenderer::SetList(list, commands.list->GetGPUVirtualAddress(), commands.listState->GetGPUVirtualAddress());
        list->ExecuteIndirect(listSignature_.Get(), 1, commands.listState.Get(), offsetof(ListState, dispatch), nullptr, 0);
        return;
    }
    // 描く数は、MaxObjectsと、countの中の数の、小さいほう。
    ID3D12CommandSignature* signature = path == GeometryPath::Mesh ? meshSignature_.Get() : drawSignature_.Get();
    list->ExecuteIndirect(signature, MaxObjects, commands.arguments.Get(), 0, commands.count.Get(), 0);
}

void Culling::EndFrame(ID3D12GraphicsCommandList7* list) const
{
    const UINT64 frameOffset = UINT64{2} * PassCount * frame_;
    for (UINT pass = 0; pass < PassCount; ++pass)
    {
        const Commands& commands = commands_[pass];
        BufferBarrier(list, commands.count.Get(), IndirectArgument, CopySource);
        BufferBarrier(list, commands.listState.Get(), MeshletListRead, CopySource);
        list->CopyBufferRegion(readback_.Get(), sizeof(UINT) * (frameOffset + pass), commands.count.Get(), 0, sizeof(UINT));
        list->CopyBufferRegion(readback_.Get(), sizeof(UINT) * (frameOffset + PassCount + pass), commands.listState.Get(),
                               offsetof(ListState, count), sizeof(UINT));
    }
}
