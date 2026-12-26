#include "Triangle.h"

#include "Pipeline.h"
#include "Shader.h"

Triangle::Triangle(const Device& device, DXGI_FORMAT renderTargetFormat)
    : rootSignature_(CreateEmptyRootSignature(device, L"Triangle Root Signature")),
      pipeline_(CreateGraphicsPipeline(device, rootSignature_.Get(), LoadShader(L"TriangleVS.cso"),
                                       LoadShader(L"TrianglePS.cso"), renderTargetFormat, L"Triangle PSO"))
{
}

void Triangle::Draw(ID3D12GraphicsCommandList* list) const
{
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); // 頂点3つごとに、1つの三角形
    list->DrawInstanced(3, 1, 0, 0);                                   // 頂点3つを、1回分
}
