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
constexpr std::size_t VertexCount = 6 * 6; // 6つの面に、三角形2つずつ

constexpr std::array<Float3, VertexCount> MakeCube()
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

    std::array<Float3, VertexCount> vertices{};
    std::size_t count = 0;
    for (const Face& face : faces)
    {
        const Float3 right = Cross(face.normal, face.up); // 外から見た右
        const Float3 topLeft = (face.normal + face.up - right) * 0.5f;
        const Float3 topRight = (face.normal + face.up + right) * 0.5f;
        const Float3 bottomRight = (face.normal - face.up + right) * 0.5f;
        const Float3 bottomLeft = (face.normal - face.up - right) * 0.5f;
        // 外から見て、時計回り。
        for (const Float3& corner : {topLeft, topRight, bottomRight, topLeft, bottomRight, bottomLeft})
        {
            vertices[count++] = corner;
        }
    }
    return vertices;
}

constexpr std::array<Float3, VertexCount> CubeVertices = MakeCube();

constexpr D3D12_INPUT_ELEMENT_DESC InputLayout{
    .SemanticName = "POSITION",
    .Format = DXGI_FORMAT_R32G32B32_FLOAT,
    .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
};

constexpr UINT ConstantCount = sizeof(CubeConstants) / sizeof(UINT); // 32ビットの値の個数

ComPtr<ID3D12RootSignature> CreateCubeRootSignature(const Device& device)
{
    const std::array<D3D12_ROOT_PARAMETER1, 2> parameters{{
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
    }};
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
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
          .StrideInBytes = sizeof(Float3),
      }
{
    const std::vector<std::byte> vertexShader = LoadShader(L"CubeVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"CubePS.cso");
    pipeline_ = CreateGraphicsPipeline(device,
                                       {.rootSignature = rootSignature_.Get(),
                                        .vertexShader = vertexShader,
                                        .pixelShader = pixelShader,
                                        .inputLayout = {&InputLayout, 1},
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

void Cube::Draw(ID3D12GraphicsCommandList* list, const CubeConstants& constants) const
{
    list->SetGraphicsRoot32BitConstants(0, ConstantCount, &constants, 0);
    list->DrawInstanced(static_cast<UINT>(VertexCount), 1, 0, 0);
}
