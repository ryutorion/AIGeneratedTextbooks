#include "RenderTexture.h"

#include "Aftermath.h"
#include "Barrier.h"

#include <array>

namespace
{
constexpr std::array<float, 4> ClearColor{0.0f, 0.0f, 0.0f, 1.0f};
constexpr float ClearDepth = 0.0f; // Reversed-Zでは、0が最も遠い

D3D12_RESOURCE_FLAGS ResourceFlags(const RenderTexture::Desc& desc)
{
    switch (desc.kind)
    {
    case RenderTexture::Kind::Color:
        return D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET |
               (desc.shaderWrite ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
    case RenderTexture::Kind::Depth:
        return D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    default:
        return D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }
}

D3D12_RESOURCE_DESC1 ResourceDesc(const RenderTexture::Desc& desc)
{
    return {
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = desc.width,
        .Height = desc.height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        // 深度は、読むときに普通の数値として見る
        .Format = desc.kind == RenderTexture::Kind::Depth ? DXGI_FORMAT_R32_TYPELESS : desc.format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = ResourceFlags(desc),
    };
}
// いつもこの値で消す、と約束しておくと、消す処理が速くなる。
D3D12_CLEAR_VALUE FastClearValue(const RenderTexture::Desc& desc)
{
    if (desc.kind == RenderTexture::Kind::Depth)
    {
        return {.Format = RenderTexture::DepthFormat, .DepthStencil = {.Depth = ClearDepth}};
    }
    return {.Format = desc.format, .Color = {ClearColor[0], ClearColor[1], ClearColor[2], ClearColor[3]}};
}
} // namespace

RenderTexture::RenderTexture(const Device& device, DescriptorHeap& descriptors, const Desc& desc, const wchar_t* name)
    : desc_(desc), name_(name), views_(descriptors.Allocate(2))
{
    const D3D12_RESOURCE_DESC1 resource = ResourceDesc(desc);
    D3D12_RESOURCE_ALLOCATION_INFO1 unused{};
    allocation_ = device.Get()->GetResourceAllocationInfo2(0, 1, &resource, &unused);
    if (desc.kind != Kind::Compute)
    {
        const D3D12_DESCRIPTOR_HEAP_DESC heap{
            .Type = desc.kind == Kind::Color ? D3D12_DESCRIPTOR_HEAP_TYPE_RTV : D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
            .NumDescriptors = 1,
        };
        device.Check(device.Get()->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)), "CreateDescriptorHeap");
        device.Check(targets_->SetName(name), "ID3D12DescriptorHeap::SetName");
    }
}

void RenderTexture::Place(const Device& device, ID3D12Heap* heap, UINT64 offset)
{
    const D3D12_CLEAR_VALUE clear = FastClearValue(desc_);
    const D3D12_RESOURCE_DESC1 resource = ResourceDesc(desc_);
    device.Check(device.Get()->CreatePlacedResource2(heap, offset, &resource, Unused.layout,
                                                     desc_.kind == Kind::Compute ? nullptr : &clear, 0, nullptr,
                                                     IID_PPV_ARGS(texture_.ReleaseAndGetAddressOf())),
                 "CreatePlacedResource2");
    CreateViews(device);
}

void RenderTexture::PlaceAlone(const Device& device)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_CLEAR_VALUE clear = FastClearValue(desc_);
    const D3D12_RESOURCE_DESC1 resource = ResourceDesc(desc_);
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &resource, ComputeRead.layout,
                                                        desc_.kind == Kind::Compute ? nullptr : &clear, nullptr, 0,
                                                        nullptr, IID_PPV_ARGS(texture_.ReleaseAndGetAddressOf())),
                 "CreateCommittedResource3");
    CreateViews(device);
}

void RenderTexture::CreateViews(const Device& device)
{
    device.Check(texture_->SetName(name_.c_str()), "ID3D12Resource::SetName");
    NameForAftermath(texture_.Get());

    D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = desc_.format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MipLevels = 1},
    };
    if (desc_.kind == Kind::Color)
    {
        device.Get()->CreateRenderTargetView(texture_.Get(), nullptr, Target()); // 形式は、テクスチャと同じ
    }
    else if (desc_.kind == Kind::Depth)
    {
        const D3D12_DEPTH_STENCIL_VIEW_DESC target{.Format = DepthFormat,
                                                   .ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D};
        device.Get()->CreateDepthStencilView(texture_.Get(), &target, Target());
        view.Format = DXGI_FORMAT_R32_FLOAT;
    }
    if (desc_.kind == Kind::Compute || desc_.shaderWrite)
    {
        device.Get()->CreateUnorderedAccessView(texture_.Get(), nullptr, nullptr, views_.Cpu(1));
    }
    device.Get()->CreateShaderResourceView(texture_.Get(), &view, views_.Cpu(0));
}

void RenderTexture::Clear(ID3D12GraphicsCommandList* list) const
{
    if (desc_.kind == Kind::Color)
    {
        list->ClearRenderTargetView(Target(), ClearColor.data(), 0, nullptr);
    }
    else
    {
        list->ClearDepthStencilView(Target(), D3D12_CLEAR_FLAG_DEPTH, ClearDepth, 0, 0, nullptr);
    }
}
