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
        D3D12_DISPATCH_MESH_ARGUMENTS dispatch; // 残りの8バイトは使わない
    };
};
static_assert(sizeof(DrawCommand) == 24);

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
    ArgumentsParameter,
    CountParameter,
    SeenParameter,
    ParameterCount,
};

ComPtr<ID3D12RootSignature> CreateCullRootSignature(const Device& device)
{
    std::array<D3D12_ROOT_PARAMETER1, ParameterCount> parameters{};
    parameters[ConstantsParameter] = {
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.ShaderRegister = 0, .Num32BitValues = sizeof(CullConstants) / sizeof(UINT)}, // register(b0)
    };
    parameters[FrameParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 1}};
    parameters[ObjectsParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}};
    parameters[MeshesParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 1}};
    parameters[ArgumentsParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0}};
    parameters[CountParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 1}};
    parameters[SeenParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 2}};
    return CreateRootSignature(device,
                               {.NumParameters = ParameterCount,
                                .pParameters = parameters.data(),
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
                               L"Cull Root Signature");
}

// DrawCommandを、GPUにどう読ませるか。typeは、unionのどちらを使うか。
ComPtr<ID3D12CommandSignature> CreateSignature(const Device& device, ID3D12RootSignature* rootSignature,
                                               D3D12_INDIRECT_ARGUMENT_TYPE type, const wchar_t* name)
{
    const std::array<D3D12_INDIRECT_ARGUMENT_DESC, 2> arguments{{
        {
            .Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT,
            .Constant = {.RootParameterIndex = MeshRenderer::DrawParameter, .Num32BitValuesToSet = 1},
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
} // namespace

Culling::Culling(const Device& device, const MeshRenderer& meshes)
    : rootSignature_(CreateCullRootSignature(device)),
      pipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"Cull.cso"), L"Cull PSO")),
      drawSignature_(CreateSignature(device, meshes.RootSignature(), D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED,
                                     L"Draw Signature")),
      meshSignature_(CreateSignature(device, meshes.RootSignature(), D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH,
                                     L"Dispatch Mesh Signature"))
{
    for (Commands& commands : commands_)
    {
        commands.arguments = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(DrawCommand) * UINT64{MaxObjects},
                                          L"Draw Commands", D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        commands.count = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(UINT), L"Draw Count",
                                      D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    }
    seen_ = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(UINT) * UINT64{MaxObjects}, L"Seen Objects",
                         D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); // 中身は0から始まる
    readback_ = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizeof(UINT) * PassCount * FrameRing::Count,
                             L"Draw Count Readback");
    void* data = nullptr;
    device.Check(readback_->Map(0, nullptr, &data), "ID3D12Resource::Map");
    results_ = static_cast<const UINT*>(data);
}

void Culling::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    std::ranges::copy(std::span(results_ + std::size_t{PassCount} * frame_, PassCount), counts_.begin());
}

void Culling::Select(ID3D12GraphicsCommandList7* list, Pass pass, const Input& input) const
{
    if (input.objectCount > MaxObjects)
    {
        throw std::runtime_error("Culling: 物の数が、命令の置き場所を超えました");
    }
    const Commands& commands = commands_[pass];

    // 数を0に戻す。
    const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER zero{commands.count->GetGPUVirtualAddress(), 0};
    list->WriteBufferImmediate(1, &zero, nullptr);
    BufferBarrier(list, commands.count.Get(), CopyDestination, ComputeWrite);

    CullConstants constants{.objectCount = input.objectCount, .pass = pass,
                            .usesMeshlets = input.path == GeometryPath::Mesh ? 1u : 0u};
    if (input.pyramid)
    {
        constants.hidesOccluded = 1;
        constants.firstLevel = input.pyramid->FirstLevel();
        constants.pyramidWidth = input.pyramid->Width();
        constants.pyramidHeight = input.pyramid->Height();
        constants.levelCount = input.pyramid->LevelCount();
    }
    list->SetComputeRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetComputeRoot32BitConstants(ConstantsParameter, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->SetComputeRootConstantBufferView(FrameParameter, input.frame);
    list->SetComputeRootShaderResourceView(ObjectsParameter, input.objects);
    list->SetComputeRootShaderResourceView(MeshesParameter, input.meshes);
    list->SetComputeRootUnorderedAccessView(ArgumentsParameter, commands.arguments->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(CountParameter, commands.count->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(SeenParameter, seen_->GetGPUVirtualAddress());
    list->Dispatch((input.objectCount + GroupSize - 1) / GroupSize, 1, 1);

    if (pass == First)
    {
        BufferBarrier(list, seen_.Get(), ComputeWrite, ComputeWrite); // Secondが書き換えるのは、読み終わってから
    }
    // 書き終わってから、描く命令として読ませる。
    BufferBarrier(list, commands.arguments.Get(), ComputeWrite, IndirectArgument);
    BufferBarrier(list, commands.count.Get(), ComputeWrite, IndirectArgument);
}

void Culling::Draw(ID3D12GraphicsCommandList* list, Pass pass, GeometryPath path) const
{
    // 描く数は、MaxObjectsと、countの中の数の、小さいほう。
    ID3D12CommandSignature* signature = path == GeometryPath::Mesh ? meshSignature_.Get() : drawSignature_.Get();
    list->ExecuteIndirect(signature, MaxObjects, commands_[pass].arguments.Get(), 0,
                          commands_[pass].count.Get(), 0);
}

void Culling::EndFrame(ID3D12GraphicsCommandList7* list) const
{
    for (UINT pass = 0; pass < PassCount; ++pass)
    {
        ID3D12Resource* count = commands_[pass].count.Get();
        BufferBarrier(list, count, IndirectArgument, CopySource);
        list->CopyBufferRegion(readback_.Get(), sizeof(UINT) * (UINT64{PassCount} * frame_ + pass), count, 0,
                               sizeof(UINT));
    }
}
