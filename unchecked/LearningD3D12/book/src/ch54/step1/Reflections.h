#pragma once

#include "Camera.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "GpuMemory.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "RenderTexture.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// レイを飛ばしてから、色を決めるまでの進め方。Reflections.cppのRayGenerationsと、同じ順に並べる。
enum class TraceOrder : UINT
{
    Together,   // TraceRayで、続けて行う
    TwoSteps,   // 2つに分けるだけ
    ByHit,      // 間で、動くシェーダーごとに並べ替えを頼む
    ByImage,    // さらに、読む画像ごとに
    Count,
};
const char* ToText(TraceOrder order);

// なめらかな面の映り込みを、レイで調べて、シーンの色に加える。
class Reflections
{
public:
    Reflections(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands);

    // 読み書きするテクスチャ。
    struct Textures
    {
        const RenderTexture& color; // 書く
        const RenderTexture& depth;
        const RenderTexture& surface;
        const RenderTexture& reflectance;
    };
    // 画素から位置を求めるための値を、GPUへ渡す。記録の前に、1つのスレッドから呼ぶ。
    D3D12_GPU_VIRTUAL_ADDRESS WriteView(UploadRing& uploads, const Camera& camera, float fovY, UINT width, UINT height,
                                        const Textures& textures) const;

    // TLASを作った後で呼ぶ。viewは、WriteViewの戻り値。
    void Draw(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input,
              D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height, TraceOrder order) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12StateObject> pipeline_;
    GpuResource shaderTable_; // シェーダーの番号札が並ぶ
};
