#include "Buffer.h"

#include "Aftermath.h"

#include <cstring>

using Microsoft::WRL::ComPtr;

namespace
{
D3D12_RESOURCE_DESC1 BufferDesc(UINT64 size, D3D12_RESOURCE_FLAGS flags)
{
    return {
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
}
} // namespace

ComPtr<ID3D12Resource> CreateBuffer(const Device& device, D3D12_HEAP_TYPE heapType, UINT64 size, const wchar_t* name,
                                    D3D12_RESOURCE_FLAGS flags)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = heapType};
    const D3D12_RESOURCE_DESC1 desc = BufferDesc(size, flags);
    ComPtr<ID3D12Resource> buffer;
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                        D3D12_BARRIER_LAYOUT_UNDEFINED, nullptr, nullptr, 0, nullptr,
                                                        IID_PPV_ARGS(&buffer)),
                 "CreateCommittedResource3");
    device.Check(buffer->SetName(name), "ID3D12Resource::SetName");
    NameForAftermath(buffer.Get());
    return buffer;
}

GpuResource CreateStaticBuffer(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                               std::span<const std::byte> data, const wchar_t* name)
{
    const ComPtr<ID3D12Resource> upload = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, data.size(), L"Upload");
    constexpr D3D12_RANGE noRead{}; // CPUからは読まない
    void* mapped = nullptr;
    device.Check(upload->Map(0, &noRead, &mapped), "ID3D12Resource::Map");
    std::memcpy(mapped, data.data(), data.size());
    upload->Unmap(0, nullptr);

    GpuResource buffer(device, memory, BufferDesc(data.size(), D3D12_RESOURCE_FLAG_NONE),
                       D3D12_BARRIER_LAYOUT_UNDEFINED, nullptr, name);
    commands.Begin()->CopyBufferRegion(buffer.Get(), 0, upload.Get(), 0, data.size());
    queue.Wait(queue.Execute(commands.End())); // uploadを壊す前に、必ず待つ
    return buffer;
}
