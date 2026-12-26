#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"

#include <windows.h>
#include <d3d12.h>

// 周りの景色。起動時にコンピュートシェーダーで作り、その後は変えない。
class EnvironmentLight
{
public:
    // 作り終わるまで待つ。
    EnvironmentLight(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                     DescriptorHeap& descriptors);

    // 物に当たる光として使うSRVの番号。
    UINT IrradianceIndex() const { return views_.Index(0); }  // 集めた光
    UINT BlurredSkyIndex() const { return views_.Index(1); }  // ぼかした景色
    UINT BrdfTableIndex() const { return views_.Index(2); }   // 反射の割合の表

    // ぼかした景色の段の数。最後の段が、粗さ1。
    static constexpr UINT16 SpecularMipCount = 7;

    // 背景に使う、空のキューブマップ。
    D3D12_GPU_DESCRIPTOR_HANDLE SkyView() const { return views_.Gpu(3); }

private:
    GpuResource sky_;
    GpuResource irradiance_;
    GpuResource specular_;
    GpuResource brdfTable_;
    DescriptorRange views_;
};
