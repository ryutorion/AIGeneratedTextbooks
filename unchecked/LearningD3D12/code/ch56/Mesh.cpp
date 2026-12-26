#include "Mesh.h"

#include "Buffer.h"
#include "Log.h"

#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>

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
    // 番号を、全部の形を合わせたときの番号にそろえる。
    MeshletData parts = BuildMeshlets(data);
    info.firstMeshlet = static_cast<UINT>(meshlets_.meshlets.size());
    info.meshletCount = static_cast<UINT>(parts.meshlets.size());
    if (info.meshletCount > MaxMeshlets)
    {
        throw std::runtime_error("GeometryPool: 1つの形のメッシュレットが多すぎます");
    }
    for (Meshlet& meshlet : parts.meshlets)
    {
        meshlet.firstVertex += static_cast<UINT>(meshlets_.vertices.size());
        meshlet.firstTriangle += static_cast<UINT>(meshlets_.triangles.size());
    }
    for (std::uint32_t& vertex : parts.vertices)
    {
        vertex += static_cast<std::uint32_t>(vertices_.size());
    }
    meshlets_.meshlets.append_range(parts.meshlets);
    meshlets_.vertices.append_range(parts.vertices);
    meshlets_.triangles.append_range(parts.triangles);

    vertices_.insert(vertices_.end(), data.vertices.begin(), data.vertices.end());
    indices_.insert(indices_.end(), data.indices.begin(), data.indices.end());
    infos_.push_back(info);
    return static_cast<UINT>(infos_.size() - 1);
}

const GeometryPool& GeometryPool::Upload(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands)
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

    const auto send = [&](const auto& values, const wchar_t* name)
    { return CreateStaticBuffer(device, memory, queue, commands, std::as_bytes(std::span(values)), name); };
    meshletBuffer_ = send(meshlets_.meshlets, L"Meshlets");
    meshletVertexBuffer_ = send(meshlets_.vertices, L"Meshlet Vertices");
    meshletTriangleBuffer_ = send(meshlets_.triangles, L"Meshlet Triangles");
    Log("メッシュレット: {}個（三角形{}個、1つに平均{:.1f}個）", meshlets_.meshlets.size(), meshlets_.triangles.size(),
        static_cast<double>(meshlets_.triangles.size()) / static_cast<double>(meshlets_.meshlets.size()));
    return *this;
}

void GeometryPool::Bind(ID3D12GraphicsCommandList* list) const
{
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->IASetIndexBuffer(&indexView_);
}

void GeometryPool::BindMeshlets(ID3D12GraphicsCommandList* list, UINT firstParameter) const
{
    const std::array<const GpuResource*, MeshletBufferCount> buffers{
        &vertexBuffer_, &infoBuffer_, &meshletBuffer_, &meshletVertexBuffer_, &meshletTriangleBuffer_};
    for (UINT i = 0; i < MeshletBufferCount; ++i)
    {
        list->SetGraphicsRootShaderResourceView(firstParameter + i, (*buffers[i])->GetGPUVirtualAddress());
    }
}

D3D12_RAYTRACING_GEOMETRY_DESC GeometryPool::RayGeometry(UINT mesh) const
{
    const MeshInfo& info = infos_[mesh];
    const std::size_t end = mesh + 1 < infos_.size() ? infos_[mesh + 1].baseVertex : vertices_.size();
    return {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles =
            {
                .IndexFormat = DXGI_FORMAT_R32_UINT,
                .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, // 頂点の先頭にある、位置だけを読む
                .IndexCount = info.indexCount,
                .VertexCount = static_cast<UINT>(end) - static_cast<UINT>(info.baseVertex),
                .IndexBuffer = indexBuffer_->GetGPUVirtualAddress() + sizeof(std::uint32_t) * UINT64{info.firstIndex},
                .VertexBuffer = {.StartAddress = vertexView_.BufferLocation + sizeof(Vertex) * UINT64(info.baseVertex),
                                 .StrideInBytes = sizeof(Vertex)},
            },
    };
}
