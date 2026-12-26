#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 三角形を1つ描く。
class Triangle
{
public:
    Triangle(const Device& device, DXGI_FORMAT renderTargetFormat);

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
};
