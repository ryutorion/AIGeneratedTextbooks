#pragma once

#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// 強い光が、周りへにじむ様子を作る。
class Bloom
{
public:
    // widthとheightは、シーンの大きさ。中では、縦も横も半分で計算する。
    Bloom(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height);

    // sceneをぼかす。終わると、Viewをどのシェーダーからも読める。
    void Draw(ID3D12GraphicsCommandList10* list, D3D12_GPU_DESCRIPTOR_HANDLE scene) const;

    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return images_[0].views.Gpu(0); }

private:
    // 横のぼかしと縦のぼかしで、交互に読み書きする2枚。
    struct Image
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        DescriptorRange views; // 0番がSRV、1番がUAV
    };

    // 1つの向きにぼかす。verticalなら縦。
    void Blur(ID3D12GraphicsCommandList10* list, const Image& source, const Image& output, bool vertical) const;

    // outputへ書く。グループの数は、呼ぶ側が決める。
    void Dispatch(ID3D12GraphicsCommandList10* list, ID3D12PipelineState* pipeline, D3D12_GPU_DESCRIPTOR_HANDLE source,
                  const Image& output, bool vertical, UINT groupsX, UINT groupsY) const;

    UINT width_;
    UINT height_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> downPipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> blurPipeline_;
    std::array<Image, 2> images_;
};
