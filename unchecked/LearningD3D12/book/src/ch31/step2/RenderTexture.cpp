#include "RenderTexture.h"

#include "Barrier.h"

namespace
{
constexpr std::array<float, 4> ClearColor{0.0f, 0.0f, 0.0f, 1.0f};
constexpr float ClearDepth = 0.0f; // Reversed-Zでは、0が最も遠い

D3D12_RESOURCE_FLAGS ResourceFlags(RenderTexture::Kind kind)
{
    switch (kind)
    {
    case RenderTexture::Kind::Color:
        return D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    case RenderTexture::Kind::Depth:
        return D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    default:
        return D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }
}

GpuResource CreateTexture(const Device& device, GpuMemory& memory, const RenderTexture::Desc& desc,
                          const wchar_t* name)
{
    const bool isDepth = desc.kind == RenderTexture::Kind::Depth;
    const D3D12_RESOURCE_DESC1 resource{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = desc.width,
        .Height = desc.height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = isDepth ? DXGI_FORMAT_R32_TYPELESS : desc.format, // 深度は、読むときに普通の数値として見る
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = ResourceFlags(desc.kind),
    };
    // いつもこの値で消す、と約束しておくと、消す処理が速くなる。
    D3D12_CLEAR_VALUE clear{.Format = desc.format,
                            .Color = {ClearColor[0], ClearColor[1], ClearColor[2], ClearColor[3]}};
    if (isDepth)
    {
        clear = {.Format = RenderTexture::DepthFormat, .DepthStencil = {.Depth = ClearDepth}};
    }
    return {device, memory, resource, ShaderRead.layout,
            desc.kind == RenderTexture::Kind::Compute ? nullptr : &clear, name};
}
} // namespace

RenderTexture::RenderTexture(const Device& device, GpuMemory& memory, DescriptorHeap& descriptors, const Desc& desc,
                             const wchar_t* name)
    : kind_(desc.kind), texture_(CreateTexture(device, memory, desc, name)), views_(descriptors.Allocate(2))
{
    if (kind_ != Kind::Compute)
    {
        const D3D12_DESCRIPTOR_HEAP_DESC heap{
            .Type = kind_ == Kind::Color ? D3D12_DESCRIPTOR_HEAP_TYPE_RTV : D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
            .NumDescriptors = 1,
        };
        device.Check(device.Get()->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)), "CreateDescriptorHeap");
        device.Check(targets_->SetName(name), "ID3D12DescriptorHeap::SetName");
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = desc.format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .Texture2D = {.MipLevels = 1},
    };
    if (kind_ == Kind::Color)
    {
        device.Get()->CreateRenderTargetView(texture_.Get(), nullptr, Target()); // 形式は、テクスチャと同じ
    }
    else if (kind_ == Kind::Depth)
    {
        const D3D12_DEPTH_STENCIL_VIEW_DESC target{.Format = DepthFormat,
                                                   .ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D};
        device.Get()->CreateDepthStencilView(texture_.Get(), &target, Target());
        view.Format = DXGI_FORMAT_R32_FLOAT;
    }
    else
    {
        device.Get()->CreateUnorderedAccessView(texture_.Get(), nullptr, nullptr, views_.Cpu(1));
    }
    device.Get()->CreateShaderResourceView(texture_.Get(), &view, views_.Cpu(0));
}

void RenderTexture::Clear(ID3D12GraphicsCommandList* list) const
{
    if (kind_ == Kind::Color)
    {
        list->ClearRenderTargetView(Target(), ClearColor.data(), 0, nullptr);
    }
    else
    {
        list->ClearDepthStencilView(Target(), D3D12_CLEAR_FLAG_DEPTH, ClearDepth, 0, 0, nullptr);
    }
}
