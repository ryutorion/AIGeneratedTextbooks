#pragma once

#include "Camera.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "FrameRing.h"
#include "GpuMemory.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "RenderTexture.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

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
    // 一緒に動くスレッドの、まとまり具合。
    struct WaveCounts
    {
        UINT waves = 0;
        UINT sameShader = 0; // 全員が、同じシェーダーへ進んだまとまり
        UINT rays = 0;
        UINT leafTests = 0; // 葉かどうかを、シェーダーが調べた回数
    };
    static constexpr UINT CountInterval = 64; // 数えると遅くなるので、64フレームに1回だけにする
    // この枠で前に数えた結果を受け取る。枠が空いてから、毎フレーム呼ぶ。
    void BeginFrame(UINT frameIndex);
    const WaveCounts& LatestWaves() const { return latest_; }
    // 今のフレームで数えた値を、CPUが読める所へ写す。DrawとDrawBushesの後で呼ぶ。
    void CopyWaves(ID3D12GraphicsCommandList7* list);

    // 画素から位置を求めるための値を、GPUへ渡す。記録の前に、1つのスレッドから呼ぶ。
    D3D12_GPU_VIRTUAL_ADDRESS WriteView(UploadRing& uploads, const Camera& camera, float fovY, UINT width, UINT height,
                                        const Textures& textures) const;

    // カメラから見える茂みを、シーンの色に描く。使い方は、Drawと同じ。
    void DrawBushes(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input,
                    D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height) const;

    // TLASを作った後で呼ぶ。viewは、WriteViewの戻り値。
    void Draw(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input,
              D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height, TraceOrder order) const;

private:
    void Dispatch(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry, const MeshRenderer::Input& input,
                  D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height, UINT rayGeneration) const;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12StateObject> pipeline_;
    GpuResource shaderTable_; // シェーダーの番号札が並ぶ
    Microsoft::WRL::ComPtr<ID3D12Resource> waves_;
    Microsoft::WRL::ComPtr<ID3D12Resource> zeros_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    const WaveCounts* results_ = nullptr;
    std::array<bool, FrameRing::Count> written_{}; // 枠ごとに、数えたかどうか
    WaveCounts latest_;
    UINT frame_ = 0;
    UINT frameCount_ = 0;
};
