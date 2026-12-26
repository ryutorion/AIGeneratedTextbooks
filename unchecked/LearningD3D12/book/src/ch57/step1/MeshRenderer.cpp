#include "MeshRenderer.h"

#include "Geometry.h"
#include "Mesh.h"
#include "Pipeline.h"
#include "RenderTexture.h"
#include "Shader.h"

#include <array>
#include <cstddef>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// メッシュレットのバッファーが入る、最初のルート引数。
constexpr UINT FirstMeshletParameter = MeshRenderer::DrawParameter + 1;
// 続けて、メッシュレットの一覧と、その数。
constexpr UINT ListParameter = FirstMeshletParameter + GeometryPool::MeshletBufferCount;
constexpr UINT ParameterCount = ListParameter + 2;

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
    std::array<D3D12_ROOT_PARAMETER1, ParameterCount> parameters{{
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
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.ShaderRegister = 0, .Num32BitValues = 1}, // register(b0)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL, // 頂点シェーダーか、メッシュシェーダー
        },
    }};
    for (UINT i = FirstMeshletParameter; i < ParameterCount; ++i)
    {
        parameters[i] = {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
            .Descriptor = {.ShaderRegister = 2 + i - FirstMeshletParameter}, // register(t2)から
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,
        };
    }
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
                                // 画像は、シェーダーがヒープから番号で選ぶ
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                                         D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
                               L"Mesh Root Signature");
}
} // namespace

MeshRenderer::MeshRenderer(const Device& device, std::span<const DXGI_FORMAT> renderTargetFormats,
                           DXGI_FORMAT depthFormat)
    : device_(device), renderTargetFormats_(std::from_range, renderTargetFormats), depthFormat_(depthFormat),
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
    const std::vector<std::byte> amplificationShader = LoadShader(L"MeshAS.cso");
    const std::vector<std::byte> meshShader = LoadShader(L"MeshMS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"MeshPS.cso");
    meshPipeline_ = CreateGraphicsPipeline(device,
                                           {.rootSignature = rootSignature_.Get(),
                                            .amplificationShader = amplificationShader,
                                            .meshShader = meshShader,
                                            .pixelShader = pixelShader,
                                            .renderTargetFormats = renderTargetFormats,
                                            .depthFormat = depthFormat},
                                           L"Meshlet PSO");
    listPipeline_ = CreateGraphicsPipeline(device,
                                           {.rootSignature = rootSignature_.Get(),
                                            .meshShader = LoadShader(L"ListMS.cso"),
                                            .pixelShader = pixelShader,
                                            .renderTargetFormats = renderTargetFormats,
                                            .depthFormat = depthFormat},
                                           L"Meshlet List PSO");
    meshShadowPipeline_ = CreateGraphicsPipeline(device,
                                                 {.rootSignature = rootSignature_.Get(),
                                                  .amplificationShader = LoadShader(L"ShadowAS.cso"),
                                                  .meshShader = LoadShader(L"ShadowMS.cso"),
                                                  .depthFormat = RenderTexture::DepthFormat,
                                                  .slopeScaledDepthBias = -2.0f},
                                                 L"Meshlet Shadow PSO");
}

const char* ToText(GeometryPath path)
{
    switch (path)
    {
    case GeometryPath::Vertex: return "頂点シェーダー";
    case GeometryPath::Mesh: return "増幅シェーダーとメッシュシェーダー";
    case GeometryPath::List: return "ExecuteIndirectの一覧とメッシュシェーダー";
    case GeometryPath::Graph: return "ワークグラフの一覧とメッシュシェーダー";
    default: return "不明";
    }
}

ComPtr<ID3D12PipelineState> MeshRenderer::CreateVariant(std::span<const std::byte> pixelShader,
                                                        const wchar_t* name, PipelineLibrary* library) const
{
    return CreateGraphicsPipeline(device_,
                                  {.rootSignature = rootSignature_.Get(),
                                   .vertexShader = vertexShader_,
                                   .pixelShader = pixelShader,
                                   .inputLayout = InputLayout,
                                   .renderTargetFormats = renderTargetFormats_,
                                   .depthFormat = depthFormat_},
                                  name, library);
}

void MeshRenderer::Bind(ID3D12GraphicsCommandList* list, const GeometryPool& geometry, const Input& input) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetGraphicsRootConstantBufferView(1, input.frame);
    SetObjects(list, input.objects);
    geometry.BindMeshlets(list, FirstMeshletParameter);
    // 頂点シェーダーだけが使う設定。メッシュシェーダーのPSOでは、読まれない。
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    geometry.Bind(list);
}

void MeshRenderer::Begin(ID3D12GraphicsCommandList* list, const GeometryPool& geometry, const Input& input,
                         GeometryPath path) const
{
    Bind(list, geometry, input);
    switch (path)
    {
    case GeometryPath::Vertex: list->SetPipelineState(pipeline_.Get()); break;
    case GeometryPath::Mesh: list->SetPipelineState(meshPipeline_.Get()); break;
    default: list->SetPipelineState(listPipeline_.Get()); break;
    }
}

void MeshRenderer::BeginShadow(ID3D12GraphicsCommandList* list, const GeometryPool& geometry, const Input& input,
                               GeometryPath path) const
{
    Bind(list, geometry, input);
    list->SetPipelineState(path == GeometryPath::Mesh ? meshShadowPipeline_.Get() : shadowPipeline_.Get());
}

void MeshRenderer::SetObjects(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS objects) const
{
    list->SetGraphicsRootShaderResourceView(0, objects);
}

void MeshRenderer::SetList(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS items,
                           D3D12_GPU_VIRTUAL_ADDRESS state)
{
    list->SetGraphicsRootShaderResourceView(ListParameter, items);
    list->SetGraphicsRootShaderResourceView(ListParameter + 1, state);
}
