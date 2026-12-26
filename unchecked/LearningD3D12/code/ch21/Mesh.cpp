#include "Mesh.h"

#include "Buffer.h"

Mesh::Mesh(const Device& device, CommandQueue& queue, CommandContext& commands, std::span<const Vertex> vertices,
           const wchar_t* name)
    : vertices_(CreateStaticBuffer(device, queue, commands, std::as_bytes(vertices), name)),
      vertexView_{
          .BufferLocation = vertices_->GetGPUVirtualAddress(),
          .SizeInBytes = static_cast<UINT>(vertices.size_bytes()),
          .StrideInBytes = sizeof(Vertex),
      },
      vertexCount_(static_cast<UINT>(vertices.size()))
{
}

void Mesh::Draw(ID3D12GraphicsCommandList* list) const
{
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &vertexView_);
    list->DrawInstanced(vertexCount_, 1, 0, 0);
}
