#include "MipGenerator.h"

#include "Barrier.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>
#include <array>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 8; // Downsample.hlslのnumthreadsと同じ

ComPtr<ID3D12RootSignature> CreateMipRootSignature(const Device& device)
{
    // ヒープに、読む段のSRVと書く段のUAVを続けて置く。
    const std::array<D3D12_DESCRIPTOR_RANGE1, 2> ranges{{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1, .OffsetInDescriptorsFromTableStart = 1},
    }};
    const std::array<D3D12_ROOT_PARAMETER1, 2> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = 2},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()),
                                .pDescriptorRanges = ranges.data()},
        },
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .MaxLOD = D3D12_FLOAT32_MAX,
    };
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = 1,
                                .pStaticSamplers = &sampler},
                               L"Mip Root Signature");
}
} // namespace

MipGenerator::MipGenerator(const Device& device)
    : device_(device), rootSignature_(CreateMipRootSignature(device)),
      pipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"Downsample.cso"), L"Mip PSO"))
{
}

DescriptorRange MipGenerator::Generate(ID3D12GraphicsCommandList10* list, DescriptorHeap& descriptors,
                                       ID3D12Resource* texture) const
{
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    if (desc.MipLevels == 1)
    {
        TextureBarrier(list, texture, CopyDestination, PixelShaderRead);
        return {};
    }
    DescriptorRange views = descriptors.Allocate((desc.MipLevels - 1u) * 2); // 段ごとに、SRVとUAV

    ID3D12DescriptorHeap* heap = descriptors.Get();
    list->SetDescriptorHeaps(1, &heap);
    list->SetComputeRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());

    TextureBarrier(list, texture, CopyDestination, ComputeRead, 0);
    for (UINT mip = 1; mip < desc.MipLevels; ++mip)
    {
        const UINT width = std::max(static_cast<UINT>(desc.Width) >> mip, 1u);
        const UINT height = std::max(desc.Height >> mip, 1u);

        const UINT view = (mip - 1) * 2;
        const D3D12_SHADER_RESOURCE_VIEW_DESC source{
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
            .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
            .Texture2D = {.MostDetailedMip = mip - 1, .MipLevels = 1},
        };
        device_.Get()->CreateShaderResourceView(texture, &source, views.Cpu(view));
        const D3D12_UNORDERED_ACCESS_VIEW_DESC output{
            .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
            .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipSlice = mip},
        };
        device_.Get()->CreateUnorderedAccessView(texture, nullptr, &output, views.Cpu(view + 1));

        const std::array<float, 2> texelSize{1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)};
        TextureBarrier(list, texture, CopyDestination, ComputeWrite, mip);
        list->SetComputeRoot32BitConstants(0, static_cast<UINT>(texelSize.size()), texelSize.data(), 0);
        list->SetComputeRootDescriptorTable(1, views.Gpu(view));
        list->Dispatch((width + GroupSize - 1) / GroupSize, (height + GroupSize - 1) / GroupSize, 1);

        // この段を書き終えてから、次の段の材料として読ませる。
        TextureBarrier(list, texture, ComputeWrite, ComputeRead, mip);
    }
    TextureBarrier(list, texture, ComputeRead, PixelShaderRead);
    return views;
}
