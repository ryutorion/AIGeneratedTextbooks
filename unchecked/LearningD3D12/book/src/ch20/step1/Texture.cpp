#include "Texture.h"

#include "Barrier.h"
#include "Buffer.h"

#include <cstddef>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; // 読むときに、GPUが光の量に直す
}

Texture::Texture(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors,
                 const Image& image, const wchar_t* name)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = image.width,
        .Height = image.height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = Format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
    };
    // 最初の仕事はコピー先。その並べ方で作る。
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                        CopyDestination.layout, nullptr, nullptr, 0, nullptr,
                                                        IID_PPV_ARGS(&texture_)),
                 "CreateCommittedResource3");
    device.Check(texture_->SetName(name), "ID3D12Resource::SetName");

    // 途中のバッファーに、どう並べて置けばよいかを尋ねる。行の間隔は、256の倍数になる。
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rowCount = 0;
    UINT64 rowSize = 0;
    UINT64 totalSize = 0;
    device.Get()->GetCopyableFootprints1(&desc, 0, 1, 0, &footprint, &rowCount, &rowSize, &totalSize);

    const ComPtr<ID3D12Resource> upload = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, totalSize, L"Upload");
    constexpr D3D12_RANGE noRead{}; // CPUからは読まない
    void* data = nullptr;
    device.Check(upload->Map(0, &noRead, &data), "ID3D12Resource::Map");
    for (std::size_t row = 0; row < rowCount; ++row)
    {
        std::memcpy(static_cast<std::byte*>(data) + row * footprint.Footprint.RowPitch,
                    image.pixels.data() + row * rowSize, rowSize);
    }
    upload->Unmap(0, nullptr);

    const D3D12_TEXTURE_COPY_LOCATION destination{
        .pResource = texture_.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
        .SubresourceIndex = 0,
    };
    const D3D12_TEXTURE_COPY_LOCATION source{
        .pResource = upload.Get(),
        .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
        .PlacedFootprint = footprint,
    };
    ID3D12GraphicsCommandList10* list = commands.Begin();
    list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    TextureBarrier(list, texture_.Get(), CopyDestination, PixelShaderRead); // 以後は、ずっと読むだけ
    queue.Wait(queue.Execute(commands.End())); // uploadを壊す前に、必ず待つ

    const UINT index = descriptors.Allocate();
    device.Get()->CreateShaderResourceView(texture_.Get(), nullptr, descriptors.Cpu(index)); // nullptrは「全体を見る」
    view_ = descriptors.Gpu(index);
}
