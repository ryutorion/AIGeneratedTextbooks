#include "StreamingTexture.h"

#include "Barrier.h"

#include <algorithm>
#include <stdexcept>

StreamingTexture::StreamingTexture(const Device& device, DescriptorHeap& descriptors, const TextureInfo& info,
                                   UINT baseMip, const wchar_t* name)
    : device_(&device), descriptors_(&descriptors), baseMip_(baseMip), mipCount_(info.mipCount),
      tilings_(info.mipCount), tileCounts_(baseMip + 1), tiles_(baseMip + 1)
{
    const D3D12_RESOURCE_DESC desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = info.mips[0].width,
        .Height = info.mips[0].height,
        .DepthOrArraySize = 1,
        .MipLevels = static_cast<UINT16>(info.mipCount),
        .Format = info.format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE, // 64KBのタイルに分かれていることだけを約束する
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS, // ある段を描画が読む間に、別の段へ書き込む
    };
    device.Check(device.Get()->CreateReservedResource2(&desc, Common.layout, nullptr, nullptr, 0, nullptr,
                                                       IID_PPV_ARGS(&resource_)),
                 "CreateReservedResource2");
    device.Check(resource_->SetName(name), "ID3D12Resource::SetName");

    // 段ごとのタイルの数を尋ねる。タイルより小さい段は、まとめて同じタイルに入る。
    UINT tilingCount = info.mipCount;
    device.Get()->GetResourceTiling(resource_.Get(), nullptr, &packed_, nullptr, &tilingCount, 0, tilings_.data());
    if (baseMip > packed_.NumStandardMips)
    {
        throw std::runtime_error("タイルより小さい段は、1つずつ付け外しできません");
    }
    for (UINT mip = 0; mip < packed_.NumStandardMips; ++mip)
    {
        const D3D12_SUBRESOURCE_TILING& tiling = tilings_[mip];
        tileCounts_[std::min(mip, baseMip)] += tiling.WidthInTiles * tiling.HeightInTiles;
    }
    tileCounts_[baseMip] += packed_.NumTilesForPackedMips;
}

void StreamingTexture::Map(CommandQueue& queue, const TilePool& pool, UINT mip, TileSet tiles)
{
    // baseMipなら、残りの段もすべてつなぐ。
    const UINT end = mip == baseMip_ ? packed_.NumStandardMips : mip + 1;
    std::vector<D3D12_TILED_RESOURCE_COORDINATE> starts;
    std::vector<D3D12_TILE_REGION_SIZE> regions;
    for (UINT i = mip; i < end; ++i)
    {
        starts.push_back({.Subresource = i});
        regions.push_back({.NumTiles = UINT{tilings_[i].WidthInTiles} * tilings_[i].HeightInTiles});
    }
    if (mip == baseMip_ && packed_.NumPackedMips > 0)
    {
        starts.push_back({.Subresource = packed_.NumStandardMips});
        regions.push_back({.NumTiles = packed_.NumTilesForPackedMips});
    }
    const UINT tileCount = static_cast<UINT>(tiles.Tiles().size());
    const std::vector<UINT> ones(tileCount, 1); // タイルは続いていないので、1つずつ番号を渡す
    queue.Get()->UpdateTileMappings(resource_.Get(), static_cast<UINT>(starts.size()), starts.data(), regions.data(),
                                    pool.Heap(), tileCount, nullptr, tiles.Tiles().data(), ones.data(),
                                    D3D12_TILE_MAPPING_FLAG_NONE);
    tiles_[mip] = std::move(tiles);
}

DescriptorRange StreamingTexture::ShowFrom(UINT mip)
{
    // 描画中のフレームが古いビューを読んでいるので、書き換えずに、新しく作る。
    const D3D12_SHADER_RESOURCE_VIEW_DESC desc{
        .Format = resource_->GetDesc().Format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MostDetailedMip = mip, .MipLevels = mipCount_ - mip},
    };
    DescriptorRange view = descriptors_->Allocate();
    device_->Get()->CreateShaderResourceView(resource_.Get(), &desc, view.Cpu());
    std::swap(view_, view);
    return view;
}
