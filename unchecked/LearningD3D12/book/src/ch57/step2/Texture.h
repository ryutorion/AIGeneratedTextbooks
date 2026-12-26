#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"
#include "Image.h"
#include "MipGenerator.h"

#include <windows.h>
#include <d3d12.h>

// シェーダーから読む画像。VRAMに置き、ディスクリプタヒープの1か所を使う。
class Texture
{
public:
    // 転送と、縮めた段の作成が終わるまで待つ。起動時に使う。
    Texture(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
            DescriptorHeap& descriptors, const MipGenerator& mips, const Image& image, const wchar_t* name);

    // 中身のあるテクスチャを受け取り、読むためのビューを作る。
    Texture(const Device& device, DescriptorHeap& descriptors, GpuResource texture);

    // シェーダーがこの画像を選ぶときの番号。
    UINT Index() const { return view_.Index(); }

    // 置いてあるヒープ。16MB以上の画像では、この画像だけが使う。
    ID3D12Heap* Heap() const { return texture_.Heap(); }

private:
    GpuResource texture_;
    DescriptorRange view_; // 先に壊れて、ヒープに番号を返す
};
