#include "BusyWork.h"

#include "Buffer.h"
#include "Pipeline.h"
#include "Shader.h"

BusyWork::BusyWork(const Device& device)
    : result_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, 256, L"Busy Result", D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
{
    const D3D12_ROOT_PARAMETER1 output{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV,
        .Descriptor = {.ShaderRegister = 0}, // register(u0)
    };
    rootSignature_ = CreateRootSignature(device, {.NumParameters = 1, .pParameters = &output}, L"Busy Root Signature");
    pipeline_ = CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BusyWork.cso"), L"Busy PSO");
}

void BusyWork::Record(ID3D12GraphicsCommandList* list, UINT groupCount) const
{
    list->SetComputeRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetComputeRootUnorderedAccessView(0, result_->GetGPUVirtualAddress());
    list->Dispatch(groupCount, 1, 1);
}
