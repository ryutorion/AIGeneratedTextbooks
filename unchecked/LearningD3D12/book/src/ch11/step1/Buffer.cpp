#include "Buffer.h"

using Microsoft::WRL::ComPtr;

ComPtr<ID3D12Resource> CreateBuffer(const Device& device, D3D12_HEAP_TYPE heapType, UINT64 size, const wchar_t* name,
                                    D3D12_RESOURCE_FLAGS flags)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = heapType};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Width = size, // バッファーでは、幅がバイト数
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = DXGI_FORMAT_UNKNOWN,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags = flags,
    };
    ComPtr<ID3D12Resource> buffer;
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                        D3D12_BARRIER_LAYOUT_UNDEFINED, nullptr, nullptr, 0, nullptr,
                                                        IID_PPV_ARGS(&buffer)),
                 "CreateCommittedResource3");
    device.Check(buffer->SetName(name), "ID3D12Resource::SetName");
    return buffer;
}
