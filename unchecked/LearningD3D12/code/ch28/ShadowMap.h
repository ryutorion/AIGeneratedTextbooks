#pragma once

#include "DescriptorHeap.h"
#include "Device.h"
#include "LinearMath.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 光の側から見た奥行きを描くテクスチャ。後で、ピクセルシェーダーから読む。
class ShadowMap
{
public:
    static constexpr DXGI_FORMAT Format = DXGI_FORMAT_D32_FLOAT;
    static constexpr UINT Size = 4096; // 縦も横も

    ShadowMap(const Device& device, DescriptorHeap& descriptors);

    // 描く前と、描き終わった後に呼ぶ。Beginは、描画先と描く範囲も設定する。
    void Begin(ID3D12GraphicsCommandList10* list) const;
    void End(ID3D12GraphicsCommandList10* list) const;

    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return view_.Gpu(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    DescriptorRange view_;
};

// 平行光の側から見る変換。toLightは光が来る向き、centerとradiusは、影を付ける範囲を囲む球。
Float4x4 LightViewProjection(const Float3& toLight, const Float3& center, float radius);
