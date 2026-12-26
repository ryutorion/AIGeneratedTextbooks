#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// 描くたびに変わる値。HLSLのShapeConstantsと、同じ順に並べる。
struct ShapeConstants
{
    std::array<float, 2> scale;
    std::array<float, 2> offset; // NDCでの、中心の位置
};

// 頂点バッファーに置いた図形を描く。
class Shape
{
public:
    Shape(const Device& device, CommandQueue& queue, CommandContext& commands, DXGI_FORMAT renderTargetFormat);

    // 描画先と、描く範囲を設定した後で呼ぶ。
    void Draw(ID3D12GraphicsCommandList* list, const ShapeConstants& constants) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_;
    D3D12_VERTEX_BUFFER_VIEW vertexView_{};
};
