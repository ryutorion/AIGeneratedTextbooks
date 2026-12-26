#pragma once

#include <windows.h>
#include <d3d12.h>

// リソースの使い方。バリアの「前」と「後」に、これを1つずつ指定する。
struct ResourceUse
{
    D3D12_BARRIER_SYNC sync;     // どの処理が使うか
    D3D12_BARRIER_ACCESS access; // どう読み書きするか
    D3D12_BARRIER_LAYOUT layout; // テクスチャの並べ方。バッファーでは使わない
};

inline constexpr ResourceUse ComputeWrite{
    D3D12_BARRIER_SYNC_COMPUTE_SHADING,
    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
    D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS,
};
inline constexpr ResourceUse CopySource{
    D3D12_BARRIER_SYNC_COPY,
    D3D12_BARRIER_ACCESS_COPY_SOURCE,
    D3D12_BARRIER_LAYOUT_COPY_SOURCE,
};

// beforeの処理が書き終わり、その値が見えるようになってから、afterの処理を始めさせる。
void BufferBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* buffer, const ResourceUse& before,
                   const ResourceUse& after);
