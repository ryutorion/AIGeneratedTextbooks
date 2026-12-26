#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "Image.h"
#include "MipGenerator.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// シェーダーから読む画像。VRAMに置き、ディスクリプタヒープの1か所を使う。
class Texture
{
public:
    // 転送と、縮めた段の作成が終わるまで待つ。起動時に使う。
    Texture(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors,
            const MipGenerator& mips, const Image& image, const wchar_t* name);

    // 描画のとき、ディスクリプタテーブルに渡す番地。
    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return view_.Gpu(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    DescriptorRange view_; // 先に壊れて、ヒープに番号を返す
};
