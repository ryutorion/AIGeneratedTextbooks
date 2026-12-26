#pragma once

#include "Device.h"
#include "LinearMath.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>
#include <vector>

// 物ごとに違う値。HLSLのObjectConstantsと、同じ順に並べる。
struct ObjectConstants
{
    Float4x4 world;
    Float4 color{1.0f, 1.0f, 1.0f, 1.0f}; // 画像の色に掛ける
    float uvScale = 1.0f;    // 1つの面に、画像を何回並べるか
    float metallic = 0.0f;   // 1なら金属、0ならそれ以外
    float roughness = 0.6f;  // 0なら鏡、1ならざらざら
    UINT texture = 0;        // 画像の番号。ディスクリプタヒープの何番目か
    UINT mesh = 0;           // 形の番号。GeometryPoolの何番目か
};

// フレームの間は変わらない値。HLSLのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    Float4x4 viewProjection;
    Float4x4 lightViewProjection; // 光の側から見る変換
    Float3 cameraPosition;
    float environmentPower; // 周りの景色から来る光に掛ける倍率
    Float3 toLight; // 光が来る向き。長さは1
    float lightPower; // 光に正面を向けた面が、受ける光の量
    // ここから下は、ディスクリプタヒープの番号。
    UINT shadowMap;
    UINT irradiance;
    UINT blurredSky;
    UINT brdfTable;
};
// HLSLの定数バッファーは、16バイトの区切りをまたぐ値を、次の区切りへ送る。ずれていないことを確かめる。
static_assert(offsetof(FrameConstants, cameraPosition) == 128 && offsetof(FrameConstants, toLight) == 144 &&
              offsetof(FrameConstants, shadowMap) == 160 && sizeof(FrameConstants) == 176);

class PipelineLibrary;

// 画像を貼った形を描くための、ルートシグネチャとパイプライン。
class MeshRenderer
{
public:
    MeshRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat);

    // 共通の設定をする。描画先と、描く範囲と、ヒープを設定した後で呼ぶ。frameは、FrameConstantsの番地。
    void Begin(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const;

    // 影のための、奥行きだけの描画を始める。
    void BeginShadow(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const;

    // Beginの設定のうち、ピクセルシェーダーだけを変えたPSOを作る。どのスレッドから呼んでもよい。
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateVariant(std::span<const std::byte> pixelShader,
                                                              const wchar_t* name,
                                                              PipelineLibrary* library = nullptr) const;

    // Beginが設定するPSO。ほかのPSOの代わりに使える。
    ID3D12PipelineState* CommonPipeline() const { return pipeline_.Get(); }

    // 描く物の番号が入る、ルート引数。間接描画の命令が、描くたびに書き換える。
    static constexpr UINT DrawParameter = 2;
    ID3D12RootSignature* RootSignature() const { return rootSignature_.Get(); }

    // Beginの後で呼ぶ。設定は、次に変えるまで残る。objectsは、ObjectConstantsが、描く数だけ並んだ場所の番地。
    void SetObjects(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS objects) const;

private:
    const Device& device_;
    DXGI_FORMAT renderTargetFormat_;
    DXGI_FORMAT depthFormat_;
    std::vector<std::byte> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> shadowPipeline_;
};
