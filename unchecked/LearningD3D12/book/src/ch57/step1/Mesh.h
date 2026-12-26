#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "Geometry.h"
#include "GpuMemory.h"
#include "LinearMath.h"
#include "Meshlet.h"

#include <windows.h>
#include <d3d12.h>

#include <cstdint>
#include <vector>

// 1つの形が、大きなバッファーのどこにあるか。HLSLのMeshInfoと、同じ順に並べる。
struct MeshInfo
{
    UINT indexCount = 0;
    UINT firstIndex = 0;
    INT baseVertex = 0;
    Float3 center;       // 形を囲む球。モデルの座標
    float radius = 0.0f;
    UINT firstMeshlet = 0;
    UINT meshletCount = 0;
};

// すべての形を詰めた、頂点と番号のバッファー。形は、加えた順の番号で呼ぶ。
class GeometryPool
{
public:
    // 1つの形の、メッシュレットの上限。CullGraph.hlslのMaxMeshletGroups × 32。
    static constexpr UINT MaxMeshlets = 1024;
    // 形を加え、番号を返す。Uploadの前に呼ぶ。
    UINT Add(const MeshData& data);

    // 加えた形を、まとめてVRAMへ送る。終わるまで待つ。戻り値は、自分自身。
    const GeometryPool& Upload(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands);

    // 頂点と番号の場所を設定する。どの形を描くときも、1回でよい。
    void Bind(ID3D12GraphicsCommandList* list) const;

    // メッシュシェーダーが読むバッファーを、続いたルート引数に設定する。順番は、Meshlet.hlsliのt2からt6。
    static constexpr UINT MeshletBufferCount = 5;
    void BindMeshlets(ID3D12GraphicsCommandList* list, UINT firstParameter) const;

    // 当たった三角形の頂点を、シェーダーが読むための番地。
    D3D12_GPU_VIRTUAL_ADDRESS Vertices() const { return vertexView_.BufferLocation; }
    D3D12_GPU_VIRTUAL_ADDRESS Indices() const { return indexView_.BufferLocation; }
    // すべてのMeshInfoが並んだ、GPUの番地。
    D3D12_GPU_VIRTUAL_ADDRESS Infos() const { return infoBuffer_->GetGPUVirtualAddress(); }
    // すべてのメッシュレットが並んだ、GPUの番地。
    D3D12_GPU_VIRTUAL_ADDRESS Meshlets() const { return meshletBuffer_->GetGPUVirtualAddress(); }

    UINT Count() const { return static_cast<UINT>(infos_.size()); }

    // 加速構造を作るための、形の説明。すべて不透明として扱う。
    D3D12_RAYTRACING_GEOMETRY_DESC RayGeometry(UINT mesh) const;

    const MeshInfo& Info(UINT mesh) const { return infos_[mesh]; }

private:
    std::vector<Vertex> vertices_;
    std::vector<std::uint32_t> indices_;
    std::vector<MeshInfo> infos_;
    GpuResource vertexBuffer_;
    GpuResource indexBuffer_;
    GpuResource infoBuffer_;
    MeshletData meshlets_; // すべての形の分
    GpuResource meshletBuffer_;
    GpuResource meshletVertexBuffer_;
    GpuResource meshletTriangleBuffer_;
    D3D12_VERTEX_BUFFER_VIEW vertexView_{};
    D3D12_INDEX_BUFFER_VIEW indexView_{};
};
