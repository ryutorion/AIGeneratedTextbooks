#include "Barrier.h"

#include <cstdint>

void BufferBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* buffer, const ResourceUse& before,
                   const ResourceUse& after)
{
    const D3D12_BUFFER_BARRIER barrier{
        .SyncBefore = before.sync,
        .SyncAfter = after.sync,
        .AccessBefore = before.access,
        .AccessAfter = after.access,
        .pResource = buffer,
        .Offset = 0,
        .Size = UINT64_MAX, // 全体。一部だけの指定は、まだ許されていない
    };
    const D3D12_BARRIER_GROUP group{
        .Type = D3D12_BARRIER_TYPE_BUFFER,
        .NumBarriers = 1,
        .pBufferBarriers = &barrier,
    };
    list->Barrier(1, &group);
}

D3D12_TEXTURE_BARRIER MakeTextureBarrier(ID3D12Resource* texture, const ResourceUse& before, const ResourceUse& after,
                                         UINT subresource)
{
    return {
        .SyncBefore = before.sync,
        .SyncAfter = after.sync,
        .AccessBefore = before.access,
        .AccessAfter = after.access,
        .LayoutBefore = before.layout,
        .LayoutAfter = after.layout,
        .pResource = texture,
        .Subresources = {.IndexOrFirstMipLevel = subresource}, // 残りが0なら、番号1つとして読まれる
    };
}

void TextureBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* texture, const ResourceUse& before,
                    const ResourceUse& after, UINT subresource)
{
    const D3D12_TEXTURE_BARRIER barrier = MakeTextureBarrier(texture, before, after, subresource);
    const D3D12_BARRIER_GROUP group{
        .Type = D3D12_BARRIER_TYPE_TEXTURE,
        .NumBarriers = 1,
        .pTextureBarriers = &barrier,
    };
    list->Barrier(1, &group);
}
