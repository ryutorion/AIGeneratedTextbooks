#include "Triangle.h"

#include "Pipeline.h"
#include "Shader.h"

Triangle::Triangle(const Device& device, DXGI_FORMAT renderTargetFormat)
    : rootSignature_(CreateEmptyRootSignature(device, L"Triangle Root Signature")),
      pipeline_(CreateGraphicsPipeline(device, rootSignature_.Get(), LoadShader(L"TriangleVS.cso"),
                                       LoadShader(L"TrianglePS.cso"), renderTargetFormat, L"Triangle PSO"))
{
}
