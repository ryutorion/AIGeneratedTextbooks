#include "MeshRenderer.h"

#include "Geometry.h"
#include "EnvironmentLight.h"
#include "Pipeline.h"
#include "RenderTexture.h"
#include "Shader.h"

#include <array>
#include <cstddef>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr std::array<D3D12_INPUT_ELEMENT_DESC, 3> InputLayout{{
    {.SemanticName = "POSITION",
     .Format = DXGI_FORMAT_R32G32B32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, position),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
    {.SemanticName = "NORMAL",
     .Format = DXGI_FORMAT_R32G32B32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, normal),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
    {.SemanticName = "TEXCOORD",
     .Format = DXGI_FORMAT_R32G32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, uv),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
}};

ComPtr<ID3D12RootSignature> CreateMeshRootSignature(const Device& device)
{
    // t0から1個。中身は、描画のときに番地で指定する。
    const D3D12_DESCRIPTOR_RANGE1 textures{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .BaseShaderRegister = 0, // register(t0)
    };
    const D3D12_DESCRIPTOR_RANGE1 shadowMap{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .BaseShaderRegister = 2, // register(t2)
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, // 番地を設定した後で、中身を描くことがある
    };
    const D3D12_DESCRIPTOR_RANGE1 environment{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = EnvironmentLight::LightViewCount,
        .BaseShaderRegister = 3, // register(t3)から
    };
    const std::array<D3D12_ROOT_PARAMETER1, 5> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
            .Descriptor = {.ShaderRegister = 1}, // register(t1)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
            .Descriptor = {.ShaderRegister = 1}, // register(b1)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &textures},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &shadowMap},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &environment},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    const std::array<D3D12_STATIC_SAMPLER_DESC, 3> samplers{{
        {
            .Filter = D3D12_FILTER_ANISOTROPIC, // 斜めに縮む向きに沿って、何回か読んで混ぜる
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, // 1を超えたら、繰り返す
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .MaxAnisotropy = 16, // 最大16回分
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 0, // register(s0)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, // 比べてから、4つの結果を混ぜる
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER, // 外側では、下のBorderColorを使う
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .ComparisonFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL, // 光に近いか、同じなら1
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK, // 0はいちばん奥。範囲の外には影がない
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 1, // register(s1)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
        {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, // 端の値を、外側にも使う
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 2, // register(s2)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                .pStaticSamplers = samplers.data(),
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
                               L"Mesh Root Signature");
}
} // namespace

MeshRenderer::MeshRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat)
    : device_(device), renderTargetFormat_(renderTargetFormat), depthFormat_(depthFormat),
      vertexShader_(LoadShader(L"MeshVS.cso")), rootSignature_(CreateMeshRootSignature(device))
{
    pipeline_ = CreateVariant(LoadShader(L"MeshPS.cso"), L"Mesh PSO");
    shadowPipeline_ = CreateGraphicsPipeline(device,
                                             {.rootSignature = rootSignature_.Get(),
                                              .vertexShader = LoadShader(L"ShadowVS.cso"),
                                              .inputLayout = InputLayout,
                                              .depthFormat = RenderTexture::DepthFormat,
                                              .slopeScaledDepthBias = -2.0f},
                                             L"Shadow PSO");
}

ComPtr<ID3D12PipelineState> MeshRenderer::CreateVariant(std::span<const std::byte> pixelShader,
                                                        const wchar_t* name, PipelineLibrary* library) const
{
    return CreateGraphicsPipeline(device_,
                                  {.rootSignature = rootSignature_.Get(),
                                   .vertexShader = vertexShader_,
                                   .pixelShader = pixelShader,
                                   .inputLayout = InputLayout,
                                   .renderTargetFormat = renderTargetFormat_,
                                   .depthFormat = depthFormat_},
                                  name, library);
}

void MeshRenderer::Begin(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame,
                         D3D12_GPU_DESCRIPTOR_HANDLE shadowMap, D3D12_GPU_DESCRIPTOR_HANDLE environment) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->SetGraphicsRootConstantBufferView(1, frame);
    list->SetGraphicsRootDescriptorTable(3, shadowMap);
    list->SetGraphicsRootDescriptorTable(4, environment);
}

void MeshRenderer::BeginShadow(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(shadowPipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->SetGraphicsRootConstantBufferView(1, frame);
}

void MeshRenderer::SetTexture(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE texture) const
{
    list->SetGraphicsRootDescriptorTable(2, texture);
}

void MeshRenderer::SetObjects(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS objects) const
{
    list->SetGraphicsRootShaderResourceView(0, objects);
}
