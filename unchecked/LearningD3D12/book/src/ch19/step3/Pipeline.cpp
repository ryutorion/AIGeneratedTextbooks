#include "Pipeline.h"

#include "Error.h"
#include "Log.h"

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

ComPtr<ID3D12RootSignature> CreateOutputRootSignature(const Device& device, const wchar_t* name)
{
    const D3D12_ROOT_PARAMETER1 parameter{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
        .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}, // HLSLのregister(u0)
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,         // コンピュートではALLを使う
    };
    return CreateRootSignature(device, {.NumParameters = 1, .pParameters = &parameter}, name);
}

ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device, ID3D12RootSignature* rootSignature,
                                                  std::span<const std::byte> shader, const wchar_t* name)
{
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc{
        .pRootSignature = rootSignature,
        .CS = {.pShaderBytecode = shader.data(), .BytecodeLength = shader.size()},
    };
    ComPtr<ID3D12PipelineState> pipeline;
    device.Check(device.Get()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)),
                 "CreateComputePipelineState");
    device.Check(pipeline->SetName(name), "ID3D12PipelineState::SetName");
    return pipeline;
}

ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device, const GraphicsPipelineDesc& contents,
                                                   const wchar_t* name)
{
    const D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{
        .pRootSignature = contents.rootSignature,
        .VS = {.pShaderBytecode = contents.vertexShader.data(), .BytecodeLength = contents.vertexShader.size()},
        .PS = {.pShaderBytecode = contents.pixelShader.data(), .BytecodeLength = contents.pixelShader.size()},
        .BlendState = {.RenderTarget = {{.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL}}},
        .SampleMask = UINT_MAX, // 0のままだと、何も書かれない
        .RasterizerState =
            {
                .FillMode = D3D12_FILL_MODE_SOLID,
                .CullMode = D3D12_CULL_MODE_BACK, // 裏を向いた三角形は描かない
                .FrontCounterClockwise = FALSE,   // 時計回りに見えるほうが表
                .DepthClipEnable = TRUE,          // 奥行きの範囲からはみ出た部分を切る
            },
        .DepthStencilState =
            {
                .DepthEnable = contents.depthFormat != DXGI_FORMAT_UNKNOWN,
                .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL,
                .DepthFunc = D3D12_COMPARISON_FUNC_GREATER, // Reversed-Zでは、大きいほど手前
                .StencilEnable = FALSE,
            },
        .InputLayout = {.pInputElementDescs = contents.inputLayout.data(),
                        .NumElements = static_cast<UINT>(contents.inputLayout.size())},
        .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        .NumRenderTargets = 1,
        .RTVFormats = {contents.renderTargetFormat},
        .DSVFormat = contents.depthFormat,
        .SampleDesc = {.Count = 1},
    };
    ComPtr<ID3D12PipelineState> pipeline;
    device.Check(device.Get()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)),
                 "CreateGraphicsPipelineState");
    device.Check(pipeline->SetName(name), "ID3D12PipelineState::SetName");
    return pipeline;
}
