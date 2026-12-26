#pragma once

#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <vector>

// 強い光が、周りへにじむ様子を作る。
class Bloom
{
public:
    // widthとheightは、シーンの大きさ。中では、縦も横も半分から始めて、さらに縮めていく。
    Bloom(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height);

    // sceneをぼかす。終わると、Viewをどのシェーダーからも読める。
    void Draw(ID3D12GraphicsCommandList10* list, D3D12_GPU_DESCRIPTOR_HANDLE scene) const;

    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return levels_[0].images[0].views.Gpu(0); }

private:
    // 横のぼかしと縦のぼかしで、交互に読み書きする2枚。
    struct Image
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        DescriptorRange views; // 0番がSRV、1番がUAV
    };

    // 1段進むごとに、縦も横も半分になる。
    struct Level
    {
        UINT width = 0;
        UINT height = 0;
        std::array<Image, 2> images;
    };

    // 1つの向きにぼかす。verticalなら縦。coarseは、混ぜる粗い段。混ぜないならnullptr。
    void Blur(ID3D12GraphicsCommandList10* list, const Level& level, bool vertical, const Image* coarse) const;

    // levelの大きさで、outputへ書く。
    void Dispatch(ID3D12GraphicsCommandList10* list, ID3D12PipelineState* pipeline, const Level& level,
                  const Image& output) const;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> downPipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> blurPipeline_;
    std::vector<Level> levels_;
};
