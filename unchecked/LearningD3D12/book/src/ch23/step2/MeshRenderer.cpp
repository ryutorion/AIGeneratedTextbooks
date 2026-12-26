#include "MeshRenderer.h"

#include "Geometry.h"
#include "Pipeline.h"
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

constexpr UINT ConstantCount = sizeof(ObjectConstants) / sizeof(UINT); // 32ビットの値の個数

ComPtr<ID3D12RootSignature> CreateMeshRootSignature(const Device& device)
{
    // t0から1個。中身は、描画のときに番地で指定する。
    const D3D12_DESCRIPTOR_RANGE1 textures{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .BaseShaderRegister = 0, // register(t0)
    };
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.ShaderRegister = 0, .Num32BitValues = ConstantCount}, // register(b0)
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
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_ANISOTROPIC, // 斜めに縮む向きに沿って、何回か読んで混ぜる
        .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, // 1を超えたら、繰り返す
        .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
        .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
        .MaxAnisotropy = 16, // 最大16回分
        .MaxLOD = D3D12_FLOAT32_MAX,
        .ShaderRegister = 0, // register(s0)
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
    };
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = 1,
                                .pStaticSamplers = &sampler,
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
                               L"Mesh Root Signature");
}
} // namespace

MeshRenderer::MeshRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat)
    : rootSignature_(CreateMeshRootSignature(device))
{
    const std::vector<std::byte> vertexShader = LoadShader(L"MeshVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"MeshPS.cso");
    pipeline_ = CreateGraphicsPipeline(device,
                                       {.rootSignature = rootSignature_.Get(),
                                        .vertexShader = vertexShader,
                                        .pixelShader = pixelShader,
                                        .inputLayout = InputLayout,
                                        .renderTargetFormat = renderTargetFormat,
                                        .depthFormat = depthFormat},
                                       L"Mesh PSO");
}

void MeshRenderer::Begin(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->SetGraphicsRootConstantBufferView(1, frame);
}

void MeshRenderer::SetTexture(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE texture) const
{
    list->SetGraphicsRootDescriptorTable(2, texture);
}

void MeshRenderer::SetObject(ID3D12GraphicsCommandList* list, const ObjectConstants& constants) const
{
    list->SetGraphicsRoot32BitConstants(0, ConstantCount, &constants, 0);
}
