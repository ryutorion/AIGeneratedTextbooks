#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 周りの景色。起動時にコンピュートシェーダーで作り、その後は変えない。
class EnvironmentLight
{
public:
    // 作り終わるまで待つ。
    EnvironmentLight(const Device& device, CommandQueue& queue, CommandContext& commands,
                     DescriptorHeap& descriptors);

    // 物に当たる光として使う、続いたSRV。集めた光、ぼかした景色、反射の割合の表の順。
    D3D12_GPU_DESCRIPTOR_HANDLE LightViews() const { return views_.Gpu(0); }
    static constexpr UINT LightViewCount = 3;

    // ぼかした景色の段の数。最後の段が、粗さ1。
    static constexpr UINT16 SpecularMipCount = 7;

    // 背景に使う、空のキューブマップ。
    D3D12_GPU_DESCRIPTOR_HANDLE SkyView() const { return views_.Gpu(LightViewCount); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> sky_;
    Microsoft::WRL::ComPtr<ID3D12Resource> irradiance_;
    Microsoft::WRL::ComPtr<ID3D12Resource> specular_;
    Microsoft::WRL::ComPtr<ID3D12Resource> brdfTable_;
    DescriptorRange views_;
};
