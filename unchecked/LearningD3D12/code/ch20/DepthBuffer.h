#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 画素ごとに、いちばん手前の奥行きを覚えておくテクスチャ。
class DepthBuffer
{
public:
    static constexpr DXGI_FORMAT Format = DXGI_FORMAT_D32_FLOAT;
    static constexpr float ClearValue = 0.0f; // Reversed-Zでは、0がいちばん奥

    DepthBuffer(const Device& device, UINT width, UINT height);

    D3D12_CPU_DESCRIPTOR_HANDLE View() const { return heap_->GetCPUDescriptorHandleForHeapStart(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
};
