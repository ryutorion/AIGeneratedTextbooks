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
inline constexpr ResourceUse ComputeRead{
    D3D12_BARRIER_SYNC_COMPUTE_SHADING,
    D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
    D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
};
inline constexpr ResourceUse CopySource{
    D3D12_BARRIER_SYNC_COPY,
    D3D12_BARRIER_ACCESS_COPY_SOURCE,
    D3D12_BARRIER_LAYOUT_COPY_SOURCE,
};
inline constexpr ResourceUse CopyDestination{
    D3D12_BARRIER_SYNC_COPY,
    D3D12_BARRIER_ACCESS_COPY_DEST,
    D3D12_BARRIER_LAYOUT_COPY_DEST,
};
// ExecuteIndirectが読む、描く命令とその数。
inline constexpr ResourceUse IndirectArgument{
    D3D12_BARRIER_SYNC_EXECUTE_INDIRECT,
    D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT,
    D3D12_BARRIER_LAYOUT_UNDEFINED, // バッファーだけに使う
};
// ExecuteIndirectが引数として読み、メッシュシェーダーも読む。
inline constexpr ResourceUse MeshletListRead{
    D3D12_BARRIER_SYNC_EXECUTE_INDIRECT | D3D12_BARRIER_SYNC_VERTEX_SHADING,
    D3D12_BARRIER_ACCESS_INDIRECT_ARGUMENT | D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
    D3D12_BARRIER_LAYOUT_UNDEFINED, // バッファーだけに使う
};
// 加速構造を作る処理が、作業用のメモリに書く。
inline constexpr ResourceUse BuildScratch{
    D3D12_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE,
    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
// 加速構造を作る処理が、加速構造を書く。
inline constexpr ResourceUse BuildWrite{
    D3D12_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE,
    D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_WRITE,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
// 加速構造を作る処理が、ほかの加速構造を読む。
inline constexpr ResourceUse BuildRead{
    D3D12_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE,
    D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_READ,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
// シェーダーから、加速構造にレイを当てる。ピクセルシェーダーだけに絞る指定は、許されていない。
inline constexpr ResourceUse Trace{
    D3D12_BARRIER_SYNC_ALL_SHADING,
    D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_READ,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
// DispatchRaysで動くシェーダーから、読み書きする。
inline constexpr ResourceUse RayTracingRead{
    D3D12_BARRIER_SYNC_RAYTRACING,
    D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
    D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
};
inline constexpr ResourceUse RayTracingWrite{
    D3D12_BARRIER_SYNC_RAYTRACING,
    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
    D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS,
};
// 詰めた後の大きさを、加速構造から読む。
inline constexpr ResourceUse PostbuildRead{
    D3D12_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO,
    D3D12_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_READ,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
// その大きさを、バッファーに書く。
inline constexpr ResourceUse PostbuildWrite{
    D3D12_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO,
    D3D12_BARRIER_ACCESS_UNORDERED_ACCESS,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};
inline constexpr ResourceUse PixelShaderRead{
    D3D12_BARRIER_SYNC_PIXEL_SHADING,
    D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
    D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
};
// コンピュートシェーダーからもピクセルシェーダーからも読む。
inline constexpr ResourceUse ShaderRead{
    D3D12_BARRIER_SYNC_ALL_SHADING,
    D3D12_BARRIER_ACCESS_SHADER_RESOURCE,
    D3D12_BARRIER_LAYOUT_SHADER_RESOURCE,
};
inline constexpr ResourceUse RenderTarget{
    D3D12_BARRIER_SYNC_RENDER_TARGET,
    D3D12_BARRIER_ACCESS_RENDER_TARGET,
    D3D12_BARRIER_LAYOUT_RENDER_TARGET,
};
inline constexpr ResourceUse DepthWrite{
    D3D12_BARRIER_SYNC_DEPTH_STENCIL,
    D3D12_BARRIER_ACCESS_DEPTH_STENCIL_WRITE,
    D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE,
};
// 提示の前後では、同じ送信の中に、待つ相手も待たせる相手もいない。
inline constexpr ResourceUse Presentation{
    D3D12_BARRIER_SYNC_NONE,
    D3D12_BARRIER_ACCESS_NO_ACCESS,
    D3D12_BARRIER_LAYOUT_PRESENT,
};

// どのキューでも通じる並べ方。バリアなしで、コピーにも、シェーダーからの読み取りにも使える。
// 別々のExecuteCommandListsなら、間のバリアも要らない。
inline constexpr ResourceUse Common{
    D3D12_BARRIER_SYNC_NONE,
    D3D12_BARRIER_ACCESS_NO_ACCESS,
    D3D12_BARRIER_LAYOUT_COMMON,
};

// 中身が要らない間の使い方。同じメモリを、別のテクスチャが使っているかもしれない。
// どの処理がそのメモリを使ったかは分からないので、すべての処理を待つ。
inline constexpr ResourceUse Unused{
    D3D12_BARRIER_SYNC_ALL,
    D3D12_BARRIER_ACCESS_NO_ACCESS,
    D3D12_BARRIER_LAYOUT_UNDEFINED,
};

// beforeの処理が書き終わり、その値が見えるようになってから、afterの処理を始めさせる。
void BufferBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* buffer, const ResourceUse& before,
                   const ResourceUse& after);

// テクスチャ用のバリアを1つ作る。複数をまとめて記録するときに使う。
D3D12_TEXTURE_BARRIER MakeTextureBarrier(ID3D12Resource* texture, const ResourceUse& before, const ResourceUse& after,
                                         UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);

// 上の働きに加えて、テクスチャの並べ方をafterに合わせて変える。subresourceは段の番号。省くと全体。
void TextureBarrier(ID3D12GraphicsCommandList7* list, ID3D12Resource* texture, const ResourceUse& before,
                    const ResourceUse& after, UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);
