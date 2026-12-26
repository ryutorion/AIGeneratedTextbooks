#pragma once

#include "Camera.h"
#include "Device.h"
#include "LinearMath.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 何も描かれていない画素に、空を描く。
class SkyRenderer
{
public:
    SkyRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat);

    // 物を描き終えてから呼ぶ。fovYは縦の画角、aspectは横÷縦。skyは、キューブマップのSRVの番地。
    // toSunは、太陽の向き。
    void Draw(ID3D12GraphicsCommandList* list, const Camera& camera, float fovY, float aspect,
              D3D12_GPU_DESCRIPTOR_HANDLE sky, const Float3& toSun) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
};
