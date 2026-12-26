#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "Geometry.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <span>

// VRAMに置いた形。
class Mesh
{
public:
    // 転送が終わるまで待つ。起動時に使う。
    Mesh(const Device& device, CommandQueue& queue, CommandContext& commands, std::span<const Vertex> vertices,
         const wchar_t* name);

    // パイプラインとルート引数を設定した後で呼ぶ。
    void Draw(ID3D12GraphicsCommandList* list) const;

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_;
    D3D12_VERTEX_BUFFER_VIEW vertexView_{};
    UINT vertexCount_ = 0;
};
