#include "UnitLoad.h"

#include "Buffer.h"
#include "Pipeline.h"
#include "Shader.h"

#include <cstddef>
#include <span>
#include <vector>

namespace
{
constexpr UINT MathGroups = 16384;
constexpr UINT MemoryGroups = 4096;
constexpr UINT ReadsPerThread = 64; // UnitMemory.hlslと同じ
constexpr UINT CacheBytes = 16 * 1024;
constexpr UINT MemoryBytes = 256 * 1024 * 1024; // L2キャッシュより、ずっと大きくする
constexpr UINT TargetSize = 2048;
constexpr UINT FillLayers = 32;
constexpr UINT TriangleCount = 4 * 1024 * 1024;
constexpr std::array TargetFormats{DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT};
} // namespace

UnitLoad::UnitLoad(const Device& device)
    : math_(device), source_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, MemoryBytes, L"Unit Source")),
      result_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 256, L"Unit Result", D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
{
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = 1}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0}},
    }};
    memorySignature_ = CreateRootSignature(
        device, {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()},
        L"Unit Memory Root Signature");
    memoryPipeline_ =
        CreateComputePipeline(device, memorySignature_.Get(), LoadShader(L"UnitMemory.cso"), L"Unit Memory PSO");

    drawSignature_ = CreateRootSignature(device, {}, L"Unit Draw Root Signature");
    const std::vector<std::byte> fullscreen = LoadShader(L"FullscreenVS.cso");
    const std::vector<std::byte> fill = LoadShader(L"UnitFillPS.cso");
    const std::vector<std::byte> triangle = LoadShader(L"UnitTriangleVS.cso");
    trianglePipeline_ = CreateGraphicsPipeline(device,
                                               {.rootSignature = drawSignature_.Get(),
                                                .vertexShader = triangle,
                                                .pixelShader = fill,
                                                .renderTargetFormats = std::span(&TargetFormats[1], 1)},
                                               L"Unit Triangle PSO");

    for (std::size_t i = 0; i < targets_.size(); ++i)
    {
        Target& target = targets_[i];
        target.fillPipeline = CreateGraphicsPipeline(device,
                                                     {.rootSignature = drawSignature_.Get(),
                                                      .vertexShader = fullscreen,
                                                      .pixelShader = fill,
                                                      .renderTargetFormats = std::span(&TargetFormats[i], 1),
                                                      .blend = true},
                                                     L"Unit Fill PSO");

        const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC1 texture{
            .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
            .Width = TargetSize,
            .Height = TargetSize,
            .DepthOrArraySize = 1,
            .MipLevels = 1,
            .Format = TargetFormats[i],
            .SampleDesc = {.Count = 1},
            .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
        };
        const D3D12_CLEAR_VALUE clear{.Format = TargetFormats[i]};
        device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &texture,
                                                            D3D12_BARRIER_LAYOUT_RENDER_TARGET, &clear, nullptr, 0,
                                                            nullptr, IID_PPV_ARGS(&target.texture)),
                     "CreateCommittedResource3");
        device.Check(target.texture->SetName(L"Unit Target"), "ID3D12Resource::SetName");
        const D3D12_DESCRIPTOR_HEAP_DESC views{.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1};
        device.Check(device.Get()->CreateDescriptorHeap(&views, IID_PPV_ARGS(&target.view)), "CreateDescriptorHeap");
        device.Check(target.view->SetName(L"Unit Target View"), "ID3D12DescriptorHeap::SetName");
        device.Get()->CreateRenderTargetView(target.texture.Get(), nullptr,
                                             target.view->GetCPUDescriptorHandleForHeapStart());
    }
}

std::uint64_t UnitLoad::WorkCount(Kind kind)
{
    switch (kind)
    {
    case Kind::Math:
        return std::uint64_t{MathGroups} * 64 * 2048; // BusyWork.hlslの繰り返し
    case Kind::Fill:
        return std::uint64_t{TargetSize} * TargetSize * FillLayers;
    case Kind::Triangles:
        return TriangleCount;
    default:
        return std::uint64_t{MemoryGroups} * 64 * ReadsPerThread;
    }
}

void UnitLoad::Record(ID3D12GraphicsCommandList* list, Kind kind, UINT amount) const
{
    if (kind == Kind::Math)
    {
        for (UINT i = 0; i < amount; ++i) // 1回のDispatchは、各方向に65,535グループまで
        {
            math_.Record(list, MathGroups);
        }
        return;
    }
    if (kind == Kind::Cache || kind == Kind::Memory)
    {
        list->SetComputeRootSignature(memorySignature_.Get());
        list->SetPipelineState(memoryPipeline_.Get());
        list->SetComputeRoot32BitConstant(0, (kind == Kind::Cache ? CacheBytes : MemoryBytes) - 1, 0);
        list->SetComputeRootShaderResourceView(1, source_->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(2, result_->GetGPUVirtualAddress());
        for (UINT i = 0; i < amount; ++i)
        {
            list->Dispatch(MemoryGroups, 1, 1);
        }
        return;
    }

    const Target& output = targets_[halfFloat || kind == Kind::Triangles ? 1 : 0];
    const D3D12_CPU_DESCRIPTOR_HANDLE target = output.view->GetCPUDescriptorHandleForHeapStart();
    constexpr D3D12_VIEWPORT viewport{.Width = TargetSize, .Height = TargetSize, .MaxDepth = 1.0f};
    constexpr D3D12_RECT scissor{0, 0, TargetSize, TargetSize};
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->SetGraphicsRootSignature(drawSignature_.Get());
    if (kind == Kind::Fill)
    {
        list->SetPipelineState(output.fillPipeline.Get());
        list->DrawInstanced(3, FillLayers * amount, 0, 0);
    }
    else
    {
        list->SetPipelineState(trianglePipeline_.Get());
        list->DrawInstanced(TriangleCount * 3, amount, 0, 0);
    }
}
