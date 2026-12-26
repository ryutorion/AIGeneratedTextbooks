#pragma once

#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "TextureFile.h"
#include "TilePool.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <utility>
#include <vector>

// すべての段の番地だけを持つ画像（予約リソース）。段ごとに、VRAMのタイルを付け外しできる。
class StreamingTexture
{
public:
    // baseMipから先の小さい段は、まとめて扱い、いつも置いておく。
    StreamingTexture(const Device& device, DescriptorHeap& descriptors, const TextureInfo& info, UINT baseMip,
                     const wchar_t* name);

    // 段に要るタイルの数。baseMipでは、そこから先のすべての段の合計。
    UINT TileCount(UINT mip) const { return tileCounts_[mip]; }

    // 段の番地に、タイルをつなぐ。つなぐのはキューの仕事なので、書き込む側は、この後の印を待つこと。
    void Map(CommandQueue& queue, const TilePool& pool, UINT mip, TileSet tiles);

    // 段のタイルを手放す。先にShowFromで、読まないようにしておく。GPUが使い終わるまで預けること。
    TileSet Unmap(UINT mip) { return std::exchange(tiles_[mip], {}); }

    // この段から先だけを、シェーダーに見せる。古いビューを返すので、GPUが使い終わるまで預けること。
    DescriptorRange ShowFrom(UINT mip);

    // 今見せているビューの番号。ShowFromを呼ぶと変わる。
    UINT Index() const { return view_.Index(); }
    ID3D12Resource* Get() const { return resource_.Get(); }

private:
    const Device* device_;
    DescriptorHeap* descriptors_;
    UINT baseMip_ = 0;
    UINT mipCount_ = 0;
    D3D12_PACKED_MIP_INFO packed_{};
    std::vector<D3D12_SUBRESOURCE_TILING> tilings_; // 段ごとの、縦と横のタイルの数
    std::vector<UINT> tileCounts_;                  // 0からbaseMipまで
    std::vector<TileSet> tiles_;                    // 0からbaseMipまで
    Microsoft::WRL::ComPtr<ID3D12Resource> resource_; // 先に壊れて、その後でタイルを返す
    DescriptorRange view_;
};
