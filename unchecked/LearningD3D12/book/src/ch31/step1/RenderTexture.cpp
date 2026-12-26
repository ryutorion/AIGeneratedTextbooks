#include "RenderTexture.h"

#include "Barrier.h"

#include <algorithm>

RenderTexture::RenderTexture(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height,
                             DXGI_FORMAT format, const Color& clearColor, const wchar_t* name)
    : view_(descriptors.Allocate()), clearColor_(clearColor)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = width,
        .Height = height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
    };
    D3D12_CLEAR_VALUE clear{.Format = format};
    std::ranges::copy(clearColor, clear.Color);
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc, ShaderRead.layout,
                                                        &clear, nullptr, 0, nullptr, IID_PPV_ARGS(&texture_)),
                 "CreateCommittedResource3");
    device.Check(texture_->SetName(name), "ID3D12Resource::SetName");

    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1};
    device.Check(device.Get()->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_)), "CreateDescriptorHeap");
    device.Check(heap_->SetName(L"Render Texture RTV Heap"), "ID3D12DescriptorHeap::SetName");
    device.Get()->CreateRenderTargetView(texture_.Get(), nullptr, Target()); // 形式は、テクスチャと同じ

    device.Get()->CreateShaderResourceView(texture_.Get(), nullptr, view_.Cpu());
}
