#include "StructureBuffer.h"

#include "Buffer.h"

using Microsoft::WRL::ComPtr;

UINT64 AlignStructure(UINT64 size)
{
    constexpr UINT64 alignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    return (size + alignment - 1) / alignment * alignment;
}

ComPtr<ID3D12Resource> CreateStructureBuffer(const Device& device, UINT64 size, const wchar_t* name)
{
    return CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, size, name,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS |
                            D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE);
}

ComPtr<ID3D12Resource> CreateScratchBuffer(const Device& device, UINT64 size, const wchar_t* name)
{
    return CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, size, name, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}
