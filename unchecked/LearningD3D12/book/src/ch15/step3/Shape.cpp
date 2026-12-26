#include "Shape.h"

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
    std::array<float, 2> position;
    std::array<float, 3> color;
};

// 正方形は、三角形2つ。どちらも時計回りに並べる。
constexpr std::array<Vertex, 6> Square{{
    {{-1.0f, 1.0f}, {1.0f, 0.2f, 0.2f}},  // 左上
    {{1.0f, 1.0f}, {1.0f, 0.9f, 0.2f}},   // 右上
    {{1.0f, -1.0f}, {0.2f, 0.9f, 0.4f}},  // 右下
    {{-1.0f, 1.0f}, {1.0f, 0.2f, 0.2f}},  // 左上
    {{1.0f, -1.0f}, {0.2f, 0.9f, 0.4f}},  // 右下
    {{-1.0f, -1.0f}, {0.2f, 0.4f, 1.0f}}, // 左下
}};

// Vertexのどこに何があるかを、シェーダーの名前と結び付ける。
constexpr std::array<D3D12_INPUT_ELEMENT_DESC, 2> InputLayout{{
    {.SemanticName = "POSITION",
     .Format = DXGI_FORMAT_R32G32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, position),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
    {.SemanticName = "COLOR",
     .Format = DXGI_FORMAT_R32G32B32_FLOAT,
     .AlignedByteOffset = offsetof(Vertex, color),
     .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA},
}};

constexpr UINT ConstantCount = sizeof(ShapeConstants) / sizeof(UINT); // 32ビットの値の個数

ComPtr<ID3D12RootSignature> CreateShapeRootSignature(const Device& device)
{
    const D3D12_ROOT_PARAMETER1 parameter{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.ShaderRegister = 0, .RegisterSpace = 0, .Num32BitValues = ConstantCount}, // register(b0)
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX, // 頂点シェーダーだけが読む
    };
    return CreateRootSignature(device,
                               {.NumParameters = 1,
                                .pParameters = &parameter,
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
                               L"Shape Root Signature");
}
} // namespace

Shape::Shape(const Device& device, CommandQueue& queue, CommandContext& commands, DXGI_FORMAT renderTargetFormat)
    : rootSignature_(CreateShapeRootSignature(device)),
      vertices_(CreateStaticBuffer(device, queue, commands, std::as_bytes(std::span(Square)), L"Square Vertices")),
      vertexView_{
          .BufferLocation = vertices_->GetGPUVirtualAddress(),
          .SizeInBytes = sizeof(Square),
          .StrideInBytes = sizeof(Vertex),
      }
{
    const std::vector<std::byte> vertexShader = LoadShader(L"ShapeVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"ShapePS.cso");
    pipeline_ = CreateGraphicsPipeline(device,
                                       {.rootSignature = rootSignature_.Get(),
                                        .vertexShader = vertexShader,
                                        .pixelShader = pixelShader,
                                        .inputLayout = InputLayout,
                                        .renderTargetFormat = renderTargetFormat},
                                       L"Shape PSO");
}

void Shape::Draw(ID3D12GraphicsCommandList* list, const ShapeConstants& constants) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->SetGraphicsRoot32BitConstants(0, ConstantCount, &constants, 0);
    list->DrawInstanced(static_cast<UINT>(Square.size()), 1, 0, 0);
}
