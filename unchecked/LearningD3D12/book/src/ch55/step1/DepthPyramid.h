#pragma once

#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 深度を、半分ずつ縮めた画像。各画素には、覆う範囲の中で最も遠い値が入る。
class DepthPyramid
{
public:
    // widthとheightは、元の深度の大きさ。
    DepthPyramid(const Device& device, GpuMemory& memory, DescriptorHeap& descriptors, UINT width, UINT height);

    // 深度からすべての段を作る。depthは、読むときのビューの番号。終わると、コンピュートシェーダーから読める。
    void Build(ID3D12GraphicsCommandList7* list, UINT depth) const;

    // 使い方は、いつもComputeWrite。
    ID3D12Resource* Get() const { return texture_.Get(); }

    // 段0の大きさ。どちらも2の累乗。
    UINT Width() const { return width_; }
    UINT Height() const { return height_; }
    // 段0のビューの番号。次の段は、次の番号。どの段も、UAVとして読む。
    UINT FirstLevel() const { return views_.Index(); }
    UINT LevelCount() const { return levelCount_; }

private:
    UINT depthWidth_;
    UINT depthHeight_;
    UINT width_;
    UINT height_;
    UINT levelCount_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    GpuResource texture_;
    DescriptorRange views_;
};
