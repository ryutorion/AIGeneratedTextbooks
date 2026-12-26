#include "Cube.h"

#include "Buffer.h"
#include "Pipeline.h"
#include "Shader.h"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
struct Vertex
{
    Float3 position;
    std::array<float, 2> uv; // 画像のどこを貼るか。左上が(0, 0)、右下が(1, 1)
};

constexpr std::size_t VertexCount = 6 * 6; // 6つの面に、三角形2つずつ

constexpr std::array<Vertex, VertexCount> MakeCube()
{
    // 面の外向きの向きと、その面を外から見たときの上。
    struct Face
    {
        Float3 normal;
        Float3 up;
    };
    constexpr std::array<Face, 6> faces{{
        {{1, 0, 0}, {0, 1, 0}},
        {{-1, 0, 0}, {0, 1, 0}},
        {{0, 1, 0}, {0, 0, 1}},
        {{0, -1, 0}, {0, 0, 1}},
        {{0, 0, 1}, {0, 1, 0}},
        {{0, 0, -1}, {0, 1, 0}},
    }};

    std::array<Vertex, VertexCount> vertices{};
    std::size_t count = 0;
    for (const Face& face : faces)
    {
        const Float3 right = Cross(face.normal, face.up); // 外から見た右
        const Vertex topLeft{(face.normal + face.up - right) * 0.5f, {0.0f, 0.0f}};
        const Vertex topRight{(face.normal + face.up + right) * 0.5f, {1.0f, 0.0f}};
        const Vertex bottomRight{(face.normal - face.up + right) * 0.5f, {1.0f, 1.0f}};
        const Vertex bottomLeft{(face.normal - face.up - right) * 0.5f, {0.0f, 1.0f}};
        // 外から見て、時計回り。
        for (const Vertex& corner : {topLeft, topRight, bottomRight, topLeft, bottomRight, bottomLeft})
        {
            vertices[count++] = corner;
        }
    }
    return vertices;
}

constexpr std::array<Vertex, VertexCount> CubeVertices = MakeCube();

constexpr std::array<D3D12_INPUT_ELEMENT_DESC, 2> InputLayout{{
    {.SemanticName = "POSITION",
     .Format = DXGI_FORMAT_R32G32B32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, position),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
    {.SemanticName = "TEXCOORD",
     .Format = DXGI_FORMAT_R32G32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, uv),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
}};

constexpr UINT ConstantCount = sizeof(CubeConstants) / sizeof(UINT); // 32ビットの値の個数

ComPtr<ID3D12RootSignature> CreateCubeRootSignature(const Device& device)
{
    // t0から1個。中身は、描画のときに番地で指定する。
    const D3D12_DESCRIPTOR_RANGE1 textures{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .BaseShaderRegister = 0, // register(t0)
        .RegisterSpace = 0,
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_NONE,
        .OffsetInDescriptorsFromTableStart = 0,
    };
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.ShaderRegister = 0, .RegisterSpace = 0, .Num32BitValues = ConstantCount}, // register(b0)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX, // 頂点シェーダーだけが読む
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV,
            .Descriptor = {.ShaderRegister = 1, .RegisterSpace = 0}, // register(b1)
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX,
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
        .RegisterSpace = 0,
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
    };
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = 1,
                                .pStaticSamplers = &sampler,
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
                               L"Cube Root Signature");
}
} // namespace

Cube::Cube(const Device& device, CommandQueue& queue, CommandContext& commands, DXGI_FORMAT renderTargetFormat,
           DXGI_FORMAT depthFormat)
    : rootSignature_(CreateCubeRootSignature(device)),
      vertices_(CreateStaticBuffer(device, queue, commands, std::as_bytes(std::span(CubeVertices)), L"Cube Vertices")),
      vertexView_{
          .BufferLocation = vertices_->GetGPUVirtualAddress(),
          .SizeInBytes = sizeof(CubeVertices),
          .StrideInBytes = sizeof(Vertex),
      }
{
    const std::vector<std::byte> vertexShader = LoadShader(L"CubeVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"CubePS.cso");
    pipeline_ = CreateGraphicsPipeline(device,
                                       {.rootSignature = rootSignature_.Get(),
                                        .vertexShader = vertexShader,
                                        .pixelShader = pixelShader,
                                        .inputLayout = InputLayout,
                                        .renderTargetFormat = renderTargetFormat,
                                        .depthFormat = depthFormat},
                                       L"Cube PSO");
}

void Cube::Begin(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->SetGraphicsRootConstantBufferView(1, frame);
}

void Cube::Draw(ID3D12GraphicsCommandList* list, const CubeConstants& constants,
                D3D12_GPU_DESCRIPTOR_HANDLE texture) const
{
    list->SetGraphicsRoot32BitConstants(0, ConstantCount, &constants, 0);
    list->SetGraphicsRootDescriptorTable(2, texture);
    list->DrawInstanced(static_cast<UINT>(VertexCount), 1, 0, 0);
}
