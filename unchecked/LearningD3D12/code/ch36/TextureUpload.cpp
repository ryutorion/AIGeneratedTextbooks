#include "TextureUpload.h"

#include "Barrier.h"
#include "Buffer.h"

#include <cstddef>

using Microsoft::WRL::ComPtr;

GpuResource CreateTexture(const Device& device, GpuMemory& memory, const TextureInfo& info, UINT firstMip,
                          const wchar_t* name)
{
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = info.mips[firstMip].width,
        .Height = info.mips[firstMip].height,
        .DepthOrArraySize = 1,
        .MipLevels = static_cast<UINT16>(info.mipCount - firstMip),
        .Format = info.format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
    };
    return {device, memory, desc, Common.layout, nullptr, name};
}

void RecordTextureUpload(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const TextureInfo& info,
                         UINT firstMip, ID3D12Resource* buffer)
{
    const UINT block = GetFormatBlock(info.format).pixels;
    const auto align = [block](UINT size) { return (size + block - 1) / block * block; }; // 端のブロックも丸ごと数える
    for (UINT i = firstMip; i < info.mipCount; ++i)
    {
        const TextureMip& mip = info.mips[i];
        const D3D12_TEXTURE_COPY_LOCATION source{
            .pResource = buffer,
            .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = {.Offset = mip.offset - info.mips[firstMip].offset,
                                .Footprint = {.Format = info.format,
                                              .Width = align(mip.width),
                                              .Height = align(mip.height),
                                              .Depth = 1,
                                              .RowPitch = mip.rowPitch}},
        };
        const D3D12_TEXTURE_COPY_LOCATION destination{
            .pResource = texture,
            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
            .SubresourceIndex = i - firstMip,
        };
        list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }
}

GpuResource LoadTextureFile(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                            const std::filesystem::path& path, UINT firstMip)
{
    const TextureFile file(path);
    const TextureInfo& info = file.Info();
    GpuResource texture = CreateTexture(device, memory, info, firstMip, path.stem().c_str());

    // CPUから書けるバッファーへ、直接読み込む。途中でメモリを写さない。
    const UINT64 begin = info.mips[firstMip].offset;
    const UINT64 size = info.fileSize - begin;
    const ComPtr<ID3D12Resource> buffer = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, size, L"Upload");
    constexpr D3D12_RANGE noRead{};
    void* mapped = nullptr;
    device.Check(buffer->Map(0, &noRead, &mapped), "ID3D12Resource::Map");
    file.Read(begin, {static_cast<std::byte*>(mapped), size});
    buffer->Unmap(0, nullptr);

    RecordTextureUpload(commands.Begin(), texture.Get(), info, firstMip, buffer.Get());
    queue.Wait(queue.Execute(commands.End())); // bufferを壊す前に、必ず待つ
    return texture;
}
