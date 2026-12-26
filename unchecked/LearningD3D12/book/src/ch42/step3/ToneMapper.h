#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 広い範囲の明るさを、画面に出せる0〜1に収める。
class ToneMapper
{
public:
    ToneMapper(const Device& device, DXGI_FORMAT outputFormat);

    // 描画先と、描く範囲と、ヒープを設定した後で呼ぶ。exposureは、収める前に掛ける倍率。
    // bloomは、ぼかした画像。bloomAmountは、その割合。
    void Draw(ID3D12GraphicsCommandList* list, D3D12_GPU_DESCRIPTOR_HANDLE scene, D3D12_GPU_DESCRIPTOR_HANDLE bloom,
              float exposure, float bloomAmount) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
};
