#include "Mesh.h"

#include "Buffer.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

Mesh::Mesh(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
           const MeshData& data, const wchar_t* name)
    : indexCount_(static_cast<UINT>(data.indices.size()))
{
    const auto vertices = std::as_bytes(std::span(data.vertices));
    vertices_ =
        CreateStaticBuffer(device, memory, queue, commands, vertices, (std::wstring(name) + L" Vertices").c_str());
    vertexView_ = {
        .BufferLocation = vertices_->GetGPUVirtualAddress(),
        .SizeInBytes = static_cast<UINT>(vertices.size()),
        .StrideInBytes = sizeof(Vertex),
    };

    // 番号が16ビットに収まる形では、半分の大きさで済ませる。
    const bool is16Bit = data.vertices.size() <= 65535;
    std::vector<std::uint16_t> narrow;
    if (is16Bit)
    {
        narrow.reserve(data.indices.size());
        for (const std::uint32_t index : data.indices)
        {
            narrow.push_back(static_cast<std::uint16_t>(index));
        }
    }
    const auto indices = is16Bit ? std::as_bytes(std::span(narrow)) : std::as_bytes(std::span(data.indices));
    indices_ = CreateStaticBuffer(device, memory, queue, commands, indices, (std::wstring(name) + L" Indices").c_str());
    indexView_ = {
        .BufferLocation = indices_->GetGPUVirtualAddress(),
        .SizeInBytes = static_cast<UINT>(indices.size()),
        .Format = is16Bit ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT,
    };
}

void Mesh::Bind(ID3D12GraphicsCommandList* list) const
{
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->IASetIndexBuffer(&indexView_);
}

void Mesh::Draw(ID3D12GraphicsCommandList* list, UINT instanceCount) const
{
    list->DrawIndexedInstanced(indexCount_, instanceCount, 0, 0, 0);
}
