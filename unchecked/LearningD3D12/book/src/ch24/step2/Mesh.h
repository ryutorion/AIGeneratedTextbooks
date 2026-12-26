#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "Geometry.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// VRAMに置いた形。
class Mesh
{
public:
    // 転送が終わるまで待つ。起動時に使う。
    Mesh(const Device& device, CommandQueue& queue, CommandContext& commands, const MeshData& data,
         const wchar_t* name);

    // 頂点と番号の場所を設定する。続けて同じ形を描くなら、1回でよい。
    void Bind(ID3D12GraphicsCommandList* list) const;

    // Bindの後で呼ぶ。同じ形を、instanceCount個描く。
    void Draw(ID3D12GraphicsCommandList* list, UINT instanceCount) const;

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> vertices_;
    Microsoft::WRL::ComPtr<ID3D12Resource> indices_;
    D3D12_VERTEX_BUFFER_VIEW vertexView_{};
    D3D12_INDEX_BUFFER_VIEW indexView_{};
    UINT indexCount_ = 0;
};
