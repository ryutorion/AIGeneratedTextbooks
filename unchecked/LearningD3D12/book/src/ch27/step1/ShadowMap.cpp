#include "ShadowMap.h"

#include "Barrier.h"
#include "DepthBuffer.h"

ShadowMap::ShadowMap(const Device& device, DescriptorHeap& descriptors) : view_(descriptors.Allocate())
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = Size,
        .Height = Size,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = DXGI_FORMAT_R32_TYPELESS, // 描くときは深度、読むときは普通の数値として見る
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
    };
    const D3D12_CLEAR_VALUE clear{.Format = Format, .DepthStencil = {.Depth = DepthBuffer::ClearValue}};
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc, PixelShaderRead.layout,
                                                        &clear, nullptr, 0, nullptr, IID_PPV_ARGS(&texture_)),
                 "CreateCommittedResource3");
    device.Check(texture_->SetName(L"Shadow Map"), "ID3D12Resource::SetName");

    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV, .NumDescriptors = 1};
    device.Check(device.Get()->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_)), "CreateDescriptorHeap");
    device.Check(heap_->SetName(L"Shadow DSV Heap"), "ID3D12DescriptorHeap::SetName");
    const D3D12_DEPTH_STENCIL_VIEW_DESC output{.Format = Format, .ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D};
    device.Get()->CreateDepthStencilView(texture_.Get(), &output, heap_->GetCPUDescriptorHandleForHeapStart());

    const D3D12_SHADER_RESOURCE_VIEW_DESC input{
        .Format = DXGI_FORMAT_R32_FLOAT,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MipLevels = 1},
    };
    device.Get()->CreateShaderResourceView(texture_.Get(), &input, view_.Cpu());
}

void ShadowMap::Begin(ID3D12GraphicsCommandList10* list) const
{
    TextureBarrier(list, texture_.Get(), PixelShaderRead, DepthWrite);
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = heap_->GetCPUDescriptorHandleForHeapStart();
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, DepthBuffer::ClearValue, 0, 0, nullptr);
    list->OMSetRenderTargets(0, nullptr, FALSE, &depth); // 色は描かない

    constexpr D3D12_VIEWPORT viewport{.Width = Size, .Height = Size, .MaxDepth = 1.0f};
    constexpr D3D12_RECT scissor{0, 0, Size, Size};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
}

void ShadowMap::End(ID3D12GraphicsCommandList10* list) const
{
    TextureBarrier(list, texture_.Get(), DepthWrite, PixelShaderRead);
}

Float4x4 LightViewProjection(const Float3& toLight, const Float3& center, float radius)
{
    const Float3 forward = toLight * -1.0f;
    const Float3 position = center - forward * radius; // 球の手前の端に置く
    return Translation(position * -1.0f) * LookTo(forward) * Orthographic(radius * 2.0f, radius * 2.0f, radius * 2.0f);
}
