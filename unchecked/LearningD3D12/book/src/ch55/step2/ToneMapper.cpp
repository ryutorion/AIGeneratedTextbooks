#include "ToneMapper.h"

#include "Pipeline.h"
#include "Shader.h"

#include <array>
#include <span>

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
    D3D12_DESCRIPTOR_RANGE1 bloom = scene;
    bloom.BaseShaderRegister = 1; // register(t1)
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = 2},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &scene},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &bloom},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
    };
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = 1,
                                .pStaticSamplers = &sampler},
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
                                        .renderTargetFormats = std::span(&outputFormat, 1)},
                                       L"Tone PSO");
}

void ToneMapper::Draw(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE scene,
                      D3D12_GPU_DESCRIPTOR_HANDLE bloom, float exposure, float bloomAmount) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetGraphicsRoot32BitConstants(0, 1, &exposure, 0);
    list->SetGraphicsRoot32BitConstants(0, 1, &bloomAmount, 1);
    list->SetGraphicsRootDescriptorTable(1, scene);
    list->SetGraphicsRootDescriptorTable(2, bloom);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0); // 頂点バッファーは使わない
}
