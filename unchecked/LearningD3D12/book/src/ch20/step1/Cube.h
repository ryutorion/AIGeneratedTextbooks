#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "LinearMath.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 描くたびに変わる値。HLSLのCubeConstantsと、同じ順に並べる。
struct CubeConstants
{
    Float4x4 world;
    float uvScale = 1.0f; // 1つの面に、画像を何回並べるか
};

// フレームの間は変わらない値。HLSLのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    Float4x4 viewProjection;
};

// 1辺が1の立方体を描く。
class Cube
{
public:
    Cube(const Device& device, CommandQueue& queue, CommandContext& commands, DXGI_FORMAT renderTargetFormat,
         DXGI_FORMAT depthFormat);

    // 共通の設定をする。描画先と、描く範囲を設定した後で呼ぶ。frameは、FrameConstantsの番地。
    void Begin(ID3D12GraphicsCommandList* list, D3D12_GPU_VIRTUAL_ADDRESS frame) const;

    // Beginの後で、立方体の数だけ呼ぶ。textureは、画像のSRVの番地。
    void Draw(ID3D12GraphicsCommandList* list, const CubeConstants& constants,
              D3D12_GPU_DESCRIPTOR_HANDLE texture) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_;
    D3D12_VERTEX_BUFFER_VIEW vertexView_{};
};
