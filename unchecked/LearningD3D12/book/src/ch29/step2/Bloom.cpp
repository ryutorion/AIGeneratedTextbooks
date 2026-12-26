#include "Bloom.h"

#include "Barrier.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 8;    // BloomDown.hlslのnumthreadsと同じ
constexpr UINT GroupLength = 64; // BloomBlur.hlslと同じ
constexpr DXGI_FORMAT ColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// Bloom.hlsliのBloomConstantsと、同じ順に並べる。
struct BloomConstants
{
    UINT width;
    UINT height;
    UINT vertical;
};

ComPtr<ID3D12Resource> CreateImage(const Device& device, UINT width, UINT height, const wchar_t* name)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = width,
        .Height = height,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .Format = ColorFormat,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    ComPtr<ID3D12Resource> texture;
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc, ShaderRead.layout, nullptr,
                                                        nullptr, 0, nullptr, IID_PPV_ARGS(&texture)),
                 "CreateCommittedResource3");
    device.Check(texture->SetName(name), "ID3D12Resource::SetName");
    return texture;
}

ComPtr<ID3D12RootSignature> CreateBloomRootSignature(const Device& device)
{
    const D3D12_DESCRIPTOR_RANGE1 source{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, // 番地を設定した後で、中身を描くことがある
    };
    const D3D12_DESCRIPTOR_RANGE1 output{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1};
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = sizeof(BloomConstants) / sizeof(UINT)},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &source},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &output},
        },
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT,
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
                               L"Bloom Root Signature");
}
} // namespace

Bloom::Bloom(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height)
    : width_(std::max(width / 2, 1u)), height_(std::max(height / 2, 1u)),
      rootSignature_(CreateBloomRootSignature(device)),
      downPipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BloomDown.cso"), L"Bloom Down PSO")),
      blurPipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BloomBlur.cso"), L"Bloom Blur PSO"))
{
    for (Image& image : images_)
    {
        image.texture = CreateImage(device, width_, height_, &image == images_.data() ? L"Bloom A" : L"Bloom B");
        image.views = descriptors.Allocate(2);
        device.Get()->CreateShaderResourceView(image.texture.Get(), nullptr, image.views.Cpu(0));
        device.Get()->CreateUnorderedAccessView(image.texture.Get(), nullptr, nullptr, image.views.Cpu(1));
    }
}

void Bloom::Blur(ID3D12GraphicsCommandList10* list, const Image& source, const Image& output, bool vertical) const
{
    const UINT length = vertical ? height_ : width_;
    const UINT lines = vertical ? width_ : height_;
    Dispatch(list, blurPipeline_.Get(), source.views.Gpu(0), output, vertical,
             (length + GroupLength - 1) / GroupLength, lines);
}

void Bloom::Dispatch(ID3D12GraphicsCommandList10* list, ID3D12PipelineState* pipeline,
                     D3D12_GPU_DESCRIPTOR_HANDLE source, const Image& output, bool vertical, UINT groupsX,
                     UINT groupsY) const
{
    const BloomConstants constants{width_, height_, vertical ? 1u : 0u};
    TextureBarrier(list, output.texture.Get(), ShaderRead, ComputeWrite);
    list->SetPipelineState(pipeline);
    list->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(UINT), &constants, 0);
    list->SetComputeRootDescriptorTable(1, source);
    list->SetComputeRootDescriptorTable(2, output.views.Gpu(1));
    list->Dispatch(groupsX, groupsY, 1);
    TextureBarrier(list, output.texture.Get(), ComputeWrite, ShaderRead);
}

void Bloom::Draw(ID3D12GraphicsCommandList10* list, D3D12_GPU_DESCRIPTOR_HANDLE scene) const
{
    list->SetComputeRootSignature(rootSignature_.Get());
    Dispatch(list, downPipeline_.Get(), scene, images_[0], false, (width_ + GroupSize - 1) / GroupSize,
             (height_ + GroupSize - 1) / GroupSize);
    Blur(list, images_[0], images_[1], false);
    Blur(list, images_[1], images_[0], true);
}
