#pragma once

#include "Device.h"
#include "FrameRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// 三角形とシェーダーの回数を、GPUに数えさせる。結果は、フレームの枠が一周した後に届く。
class GeometryCounter
{
public:
    static constexpr UINT ScopeCount = 2; // 1フレームで測れる区間の数

    struct Counts
    {
        UINT64 shaderRuns = 0;    // 頂点シェーダーか、メッシュシェーダーのスレッドが動いた回数
        UINT64 triangles = 0;     // ラスタライザーへ送られた三角形
        UINT64 drawnTriangles = 0; // 画面からはみ出した物などを除いた後
    };

    explicit GeometryCounter(const Device& device);

    // この枠で前に数えた結果を受け取る。枠が空いてから呼ぶこと。
    void BeginFrame(UINT frameIndex);

    // 区間の始まりと終わり。同じコマンドリストで呼ぶ。scopeは、0からScopeCount - 1。
    void Begin(ID3D12GraphicsCommandList* list, UINT scope) const;
    void End(ID3D12GraphicsCommandList* list, UINT scope) const;

    // 区間を数えなかったフレームでも、値が残らないように、countには今回使った区間の数を渡す。
    void EndFrame(ID3D12GraphicsCommandList* list, UINT count);

    // すべての区間の合計。
    const Counts& Latest() const { return latest_; }

private:
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> queries_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    const D3D12_QUERY_DATA_PIPELINE_STATISTICS1* results_ = nullptr;
    std::array<UINT, FrameRing::Count> used_{}; // 枠ごとの、数えた区間の数
    Counts latest_;
    UINT frame_ = 0;
};
