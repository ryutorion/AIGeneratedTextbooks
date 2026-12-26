#include "ToneMapper.h"

#include "Pipeline.h"
#include "Shader.h"

#include <array>

using Microsoft::WRL::ComPtr;

namespace
{
ComPtr<ID3D12RootSignature> CreateToneRootSignature(const Device& device)
{
    const D3D12_DESCRIPTOR_RANGE1 scene{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, // 番地を設定した後で、中身を描くことがある
    };
    const std::array<D3D12_ROOT_PARAMETER1, 2> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = 1},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &scene},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    return CreateRootSignature(
        device, {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()},
        L"Tone Root Signature");
}
} // namespace

ToneMapper::ToneMapper(const Device& device, DXGI_FORMAT outputFormat) : rootSignature_(CreateToneRootSignature(device))
{
    const std::vector<std::byte> vertexShader = LoadShader(L"FullscreenVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"ToneMapPS.cso");
    pipeline_ = CreateGraphicsPipeline(device,
                                       {.rootSignature = rootSignature_.Get(),
                                        .vertexShader = vertexShader,
                                        .pixelShader = pixelShader,
                                        .renderTargetFormat = outputFormat},
                                       L"Tone PSO");
}

void ToneMapper::Draw(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE scene, float exposure) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetGraphicsRoot32BitConstants(0, 1, &exposure, 0);
    list->SetGraphicsRootDescriptorTable(1, scene);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0); // 頂点バッファーは使わない
}
