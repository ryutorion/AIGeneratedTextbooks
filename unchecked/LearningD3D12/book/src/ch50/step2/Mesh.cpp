#include "Mesh.h"

#include "Buffer.h"

#include <algorithm>
#include <span>

namespace
{
// 中心を箱の真ん中に置いた球。最小の球ではないが、必ず全体を囲む。
void SetBounds(MeshInfo& info, std::span<const Vertex> vertices)
{
    Float3 low = vertices[0].position;
    Float3 high = low;
    for (const Vertex& vertex : vertices)
    {
        const Float3& p = vertex.position;
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    info.center = (low + high) * 0.5f;
    for (const Vertex& vertex : vertices)
    {
        info.radius = std::max(info.radius, Length(vertex.position - info.center));
    }
}
} // namespace

UINT GeometryPool::Add(const MeshData& data)
{
    MeshInfo info{
        .indexCount = static_cast<UINT>(data.indices.size()),
        .firstIndex = static_cast<UINT>(indices_.size()),
        .baseVertex = static_cast<INT>(vertices_.size()),
    };
    SetBounds(info, data.vertices);
    vertices_.insert(vertices_.end(), data.vertices.begin(), data.vertices.end());
    indices_.insert(indices_.end(), data.indices.begin(), data.indices.end());
    infos_.push_back(info);
    return static_cast<UINT>(infos_.size() - 1);
}

void GeometryPool::Upload(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands)
{
    const auto vertices = std::as_bytes(std::span(vertices_));
    vertexBuffer_ = CreateStaticBuffer(device, memory, queue, commands, vertices, L"All Vertices");
    vertexView_ = {
        .BufferLocation = vertexBuffer_->GetGPUVirtualAddress(),
        .SizeInBytes = static_cast<UINT>(vertices.size()),
        .StrideInBytes = sizeof(Vertex),
    };

    // 番号は、形の中での番号のまま残す。32ビットにそろえて、設定の切り替えをなくす。
    const auto indices = std::as_bytes(std::span(indices_));
    indexBuffer_ = CreateStaticBuffer(device, memory, queue, commands, indices, L"All Indices");
    indexView_ = {
        .BufferLocation = indexBuffer_->GetGPUVirtualAddress(),
        .SizeInBytes = static_cast<UINT>(indices.size()),
        .Format = DXGI_FORMAT_R32_UINT,
    };
    infoBuffer_ =
        CreateStaticBuffer(device, memory, queue, commands, std::as_bytes(std::span(infos_)), L"Mesh Infos");
}

void GeometryPool::Bind(ID3D12GraphicsCommandList* list) const
{
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->IASetIndexBuffer(&indexView_);
}
