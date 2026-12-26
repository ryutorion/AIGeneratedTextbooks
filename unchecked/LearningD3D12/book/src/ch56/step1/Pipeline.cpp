#include "Pipeline.h"

#include "Error.h"
#include "Log.h"
#include "PipelineLibrary.h"
#include "Shader.h"

#include <algorithm>
#include <string_view>

using Microsoft::WRL::ComPtr;

ComPtr<ID3D12RootSignature> CreateRootSignature(const Device& device, const D3D12_ROOT_SIGNATURE_DESC1& contents,
                                                const wchar_t* name)
{
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{
        .Version = D3D_ROOT_SIGNATURE_VERSION_1_1,
        .Desc_1_1 = contents,
    };

    // いったんバイト列に変換してから、作る。
    ComPtr<ID3DBlob> bytes;
    ComPtr<ID3DBlob> message;
    const HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &bytes, &message);
    if (message)
    {
        Log("{}", std::string_view(static_cast<const char*>(message->GetBufferPointer())));
    }
    ThrowIfFailed(hr, "D3D12SerializeVersionedRootSignature");

    ComPtr<ID3D12RootSignature> rootSignature;
    device.Check(device.Get()->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                                   IID_PPV_ARGS(&rootSignature)),
                 "CreateRootSignature");
    device.Check(rootSignature->SetName(name), "ID3D12RootSignature::SetName");
    return rootSignature;
}

ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device, ID3D12RootSignature* rootSignature,
                                                  std::span<const std::byte> shader, const wchar_t* name,
                                                  D3D12_PIPELINE_STATE_FLAGS flags)
{
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc{
        .pRootSignature = rootSignature,
        .CS = {.pShaderBytecode = shader.data(), .BytecodeLength = shader.size()},
        .Flags = flags,
    };
    ComPtr<ID3D12PipelineState> pipeline;
    device.Check(device.Get()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)),
                 "CreateComputePipelineState");
    device.Check(pipeline->SetName(name), "ID3D12PipelineState::SetName");
    return pipeline;
}

namespace
{
// PSOの設定を1つ、種類を付けて置く。並べた物を、そのままデバイスに渡せる。
#pragma warning(push)
#pragma warning(disable : 4324) // 8バイトの区切りに合わせるための、すき間ができる
template <D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type, class T>
struct alignas(void*) Setting
{
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type = Type;
    T value{};
};
#pragma warning(pop)

// メッシュシェーダーのPSO。頂点シェーダーと同じ設定を、descから写す。
ComPtr<ID3D12PipelineState> CreateMeshPipeline(const Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
                                               const GraphicsPipelineDesc& contents)
{
    struct
    {
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE, ID3D12RootSignature*> rootSignature;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS, D3D12_SHADER_BYTECODE> amplification;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS, D3D12_SHADER_BYTECODE> mesh;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS, D3D12_SHADER_BYTECODE> pixel;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND, D3D12_BLEND_DESC> blend;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK, UINT> sampleMask;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER, D3D12_RASTERIZER_DESC> rasterizer;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL, D3D12_DEPTH_STENCIL_DESC> depthStencil;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS, D3D12_RT_FORMAT_ARRAY> renderTargets;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT, DXGI_FORMAT> depthFormat;
        Setting<D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC, DXGI_SAMPLE_DESC> sample;
    } stream;
    stream.rootSignature.value = desc.pRootSignature;
    stream.amplification.value = {contents.amplificationShader.data(), contents.amplificationShader.size()};
    stream.mesh.value = {contents.meshShader.data(), contents.meshShader.size()};
    stream.pixel.value = desc.PS;
    stream.blend.value = desc.BlendState;
    stream.sampleMask.value = desc.SampleMask;
    stream.rasterizer.value = desc.RasterizerState;
    stream.depthStencil.value = desc.DepthStencilState;
    stream.renderTargets.value = {.NumRenderTargets = desc.NumRenderTargets};
    std::ranges::copy(desc.RTVFormats, stream.renderTargets.value.RTFormats);
    stream.depthFormat.value = desc.DSVFormat;
    stream.sample.value = desc.SampleDesc;

    const D3D12_PIPELINE_STATE_STREAM_DESC streamDesc{
        .SizeInBytes = sizeof(stream),
        .pPipelineStateSubobjectStream = &stream,
    };
    ComPtr<ID3D12PipelineState> pipeline;
    device.Check(device.Get()->CreatePipelineState(&streamDesc, IID_PPV_ARGS(&pipeline)), "CreatePipelineState");
    return pipeline;
}
} // namespace

ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device, const GraphicsPipelineDesc& contents,
                                                   const wchar_t* name, PipelineLibrary* library)
{
    const D3D12_RENDER_TARGET_BLEND_DESC blend{
        .BlendEnable = contents.blend,
        .SrcBlend = D3D12_BLEND_SRC_ALPHA,
        .DestBlend = D3D12_BLEND_INV_SRC_ALPHA,
        .BlendOp = D3D12_BLEND_OP_ADD,
        .SrcBlendAlpha = D3D12_BLEND_ONE,
        .DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA,
        .BlendOpAlpha = D3D12_BLEND_OP_ADD,
        .RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL,
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{
        .pRootSignature = contents.rootSignature,
        .VS = {.pShaderBytecode = contents.vertexShader.data(), .BytecodeLength = contents.vertexShader.size()},
        .PS = {.pShaderBytecode = contents.pixelShader.data(), .BytecodeLength = contents.pixelShader.size()},
        .BlendState = {.RenderTarget = {blend}}, // 1枚目の設定を、全部に使う
        .SampleMask = UINT_MAX, // 0のままだと、何も書かれない
        .RasterizerState =
            {
                .FillMode = D3D12_FILL_MODE_SOLID,
                .CullMode = D3D12_CULL_MODE_BACK, // 裏を向いた三角形は描かない
                .FrontCounterClockwise = FALSE,   // 時計回りに見えるほうが表
                .SlopeScaledDepthBias = contents.slopeScaledDepthBias,
                .DepthClipEnable = TRUE,          // 奥行きの範囲からはみ出た部分を切る
            },
        .DepthStencilState =
            {
                .DepthEnable = contents.depthFormat != DXGI_FORMAT_UNKNOWN,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
                .DepthFunc = contents.depthComparison,
                .StencilEnable = FALSE,
            },
        .InputLayout = {.pInputElementDescs = contents.inputLayout.data(),
                        .NumElements = static_cast<UINT>(contents.inputLayout.size())},
        .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        .NumRenderTargets = static_cast<UINT>(contents.renderTargetFormats.size()),
        .DSVFormat = contents.depthFormat,
        .SampleDesc = {.Count = 1},
    };
    std::ranges::copy(contents.renderTargetFormats, desc.RTVFormats);
    ComPtr<ID3D12PipelineState> pipeline;
    if (!contents.meshShader.empty())
    {
        pipeline = CreateMeshPipeline(device, desc, contents);
    }
    else if (library)
    {
        // 中身が変わったら別の物になるよう、シェーダーのハッシュを名前に入れる。
        pipeline = library->Get(name + (L" " + ShaderHash(contents.pixelShader)), desc);
    }
    else
    {
        device.Check(device.Get()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)),
                     "CreateGraphicsPipelineState");
    }
    device.Check(pipeline->SetName(name), "ID3D12PipelineState::SetName");
    return pipeline;
}
