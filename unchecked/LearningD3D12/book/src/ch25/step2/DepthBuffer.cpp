#include "DepthBuffer.h"

DepthBuffer::DepthBuffer(const Device& device, UINT width, UINT height)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = width,
        .Height = height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = Format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE,
    };
    // いつもこの値で消す、と約束しておくと、消す処理が速くなる。
    const D3D12_CLEAR_VALUE clear{.Format = Format, .DepthStencil = {.Depth = ClearValue}};

    // 作った時点で、書き込める並べ方にしておく。ずっと深度としてだけ使うので、バリアは要らない。
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                        D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE, &clear, nullptr, 0,
                                                        nullptr, IID_PPV_ARGS(&texture_)),
                 "CreateCommittedResource3");
    device.Check(texture_->SetName(L"Depth Buffer"), "ID3D12Resource::SetName");

    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV, .NumDescriptors = 1};
    device.Check(device.Get()->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_)), "CreateDescriptorHeap");
    device.Check(heap_->SetName(L"Depth DSV Heap"), "ID3D12DescriptorHeap::SetName");
    device.Get()->CreateDepthStencilView(texture_.Get(), nullptr, View());
}
