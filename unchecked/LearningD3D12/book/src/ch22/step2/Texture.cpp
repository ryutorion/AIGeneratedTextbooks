#include "Texture.h"

#include "Barrier.h"
#include "Buffer.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;      // SRGBとUNORMの両方で見るため、型は決めない
constexpr DXGI_FORMAT ViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; // 読むときに、GPUが光の量に直す
}

Texture::Texture(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors,
                 const MipGenerator& mips, const Image& image, const wchar_t* name)
{
    // 半分にし続けて、1×1になるまでの段の数。
    const UINT mipCount = static_cast<UINT>(std::bit_width(std::max(image.width, image.height)));
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = image.width,
        .Height = image.height,
        .DepthOrArraySize = 1,
        .MipLevels = static_cast<UINT16>(mipCount),
        .Format = Format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, // 縮めた段を、シェーダーから書く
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
    mips.Generate(list, descriptors, texture_.Get()); // 終わると、ピクセルシェーダーから読める並べ方になる
    queue.Wait(queue.Execute(commands.End())); // uploadを壊す前に、必ず待つ

    const UINT index = descriptors.Allocate();
    const D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = ViewFormat,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MipLevels = mipCount},
    };
    device.Get()->CreateShaderResourceView(texture_.Get(), &view, descriptors.Cpu(index));
    view_ = descriptors.Gpu(index);
}
