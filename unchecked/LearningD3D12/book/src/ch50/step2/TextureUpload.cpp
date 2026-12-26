#include "TextureUpload.h"

#include "Buffer.h"

#include <cstddef>

using Microsoft::WRL::ComPtr;

void RecordTextureUpload(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const TextureInfo& info,
                         UINT firstMip, UINT mipCount, ID3D12Resource* buffer, UINT64 bufferBegin)
{
    const UINT block = GetFormatBlock(info.format).pixels;
    const auto align = [block](UINT size) { return (size + block - 1) / block * block; }; // 端のブロックも丸ごと数える
    for (UINT i = firstMip; i < firstMip + mipCount; ++i)
    {
        const TextureMip& mip = info.mips[i];
        const D3D12_TEXTURE_COPY_LOCATION source{
            .pResource = buffer,
            .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = {.Offset = mip.offset - bufferBegin,
                                .Footprint = {.Format = info.format,
                                              .Width = align(mip.width),
                                              .Height = align(mip.height),
                                              .Depth = 1,
                                              .RowPitch = mip.rowPitch}},
        };
        const D3D12_TEXTURE_COPY_LOCATION destination{
            .pResource = texture,
            .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
            .SubresourceIndex = i,
        };
        list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    }
}

void UploadTextureFile(const Device& device, CommandQueue& queue, CommandContext& commands, const TextureFile& file,
                       UINT firstMip, ID3D12Resource* texture)
{
    // CPUから書けるバッファーへ、直接読み込む。途中でメモリを写さない。
    const TextureInfo& info = file.Info();
    const UINT64 begin = info.mips[firstMip].offset;
    const UINT64 size = info.fileSize - begin;
    const ComPtr<ID3D12Resource> buffer = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, size, L"Upload");
    constexpr D3D12_RANGE noRead{};
    void* mapped = nullptr;
    device.Check(buffer->Map(0, &noRead, &mapped), "ID3D12Resource::Map");
    file.Read(begin, {static_cast<std::byte*>(mapped), size});
    buffer->Unmap(0, nullptr);

    RecordTextureUpload(commands.Begin(), texture, info, firstMip, info.mipCount - firstMip, buffer.Get(), begin);
    queue.Wait(queue.Execute(commands.End())); // bufferを壊す前に、必ず待つ
}
