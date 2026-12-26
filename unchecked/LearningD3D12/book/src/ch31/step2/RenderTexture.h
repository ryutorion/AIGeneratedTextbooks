#pragma once

#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// GPUが書き、その後でシェーダーから読むテクスチャ。
class RenderTexture
{
public:
    // 書き方。
    enum class Kind
    {
        Color,   // 描画先として書く
        Depth,   // 深度として書く
        Compute, // コンピュートシェーダーから書く
    };
    struct Desc
    {
        UINT width = 0;
        UINT height = 0;
        Kind kind = Kind::Color;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // Depthでは、常にDepthFormat
    };

    static constexpr DXGI_FORMAT DepthFormat = DXGI_FORMAT_D32_FLOAT;

    // 作った直後は、ShaderReadの使い方。書く前後のバリアは、RenderGraphに任せる。
    RenderTexture(const Device& device, GpuMemory& memory, DescriptorHeap& descriptors, const Desc& desc,
                  const wchar_t* name);

    ID3D12Resource* Get() const { return texture_.Get(); }

    // 全体を消す。色は黒、深度は最も遠い0。ColorかDepthで使える。
    void Clear(ID3D12GraphicsCommandList* list) const;

    // 書くときのビュー。ColorかDepthなら、描画先として設定する。
    D3D12_CPU_DESCRIPTOR_HANDLE Target() const { return targets_->GetCPUDescriptorHandleForHeapStart(); }
    // 書くときのビュー。Computeなら、シェーダーに渡す。
    D3D12_GPU_DESCRIPTOR_HANDLE Output() const { return views_.Gpu(1); }
    // 読むときのビュー。
    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return views_.Gpu(0); }

private:
    Kind kind_;
    GpuResource texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> targets_; // RTVかDSV。Computeでは空
    DescriptorRange views_;                                // 0番がSRV、1番がUAV
};
