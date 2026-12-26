#include "Pipeline.h"

#include "Error.h"
#include "Log.h"

#include <string_view>

using Microsoft::WRL::ComPtr;

ComPtr<ID3D12RootSignature> CreateOutputRootSignature(const Device& device, const wchar_t* name)
{
    const D3D12_ROOT_PARAMETER1 parameter{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
        .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}, // HLSLのregister(u0)
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL,         // コンピュートではALLを使う
    };
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{
        .Version = D3D_ROOT_SIGNATURE_VERSION_1_1,
        .Desc_1_1 = {.NumParameters = 1, .pParameters = &parameter},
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
