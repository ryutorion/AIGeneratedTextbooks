#pragma once

#include "Barrier.h"
#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// 描画先にして、その後でシェーダーから読むテクスチャ。
class RenderTexture
{
public:
    using Color = std::array<float, 4>;

    // clearColorは、Clearで塗る色。作るときに決めておくと、消す処理が速くなる。
    RenderTexture(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height, DXGI_FORMAT format,
                  const Color& clearColor, const wchar_t* name);

    // ピクセルシェーダーから読める状態と、描ける状態を行き来する。作った直後は、読める状態。
    void BeginRendering(ID3D12GraphicsCommandList10* list) const
    {
        TextureBarrier(list, texture_.Get(), PixelShaderRead, RenderTarget);
    }
    void EndRendering(ID3D12GraphicsCommandList10* list) const
    {
        TextureBarrier(list, texture_.Get(), RenderTarget, PixelShaderRead);
    }
    void Clear(ID3D12GraphicsCommandList* list) const
    {
        list->ClearRenderTargetView(Target(), clearColor_.data(), 0, nullptr);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Target() const { return heap_->GetCPUDescriptorHandleForHeapStart(); }
    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return view_.Gpu(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    DescriptorRange view_;
    Color clearColor_;
};
