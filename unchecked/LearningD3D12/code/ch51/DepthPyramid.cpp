#include "DepthPyramid.h"

#include "Barrier.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>
#include <bit>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 8; // DepthReduce.hlslのnumthreadsと同じ

// DepthReduce.hlslのReduceConstantsと、同じ順に並べる。
struct ReduceConstants
{
    UINT sourceWidth;
    UINT sourceHeight;
    UINT outputWidth;
    UINT outputHeight;
    UINT source;
    UINT output;
    UINT isDepth;
};

ComPtr<ID3D12RootSignature> CreateReduceRootSignature(const Device& device)
{
    const D3D12_ROOT_PARAMETER1 constants{
        .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
        .Constants = {.Num32BitValues = sizeof(ReduceConstants) / sizeof(UINT)},
    };
    return CreateRootSignature(device,
                               {.NumParameters = 1,
                                .pParameters = &constants,
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
                               L"Depth Reduce Root Signature");
}
} // namespace

DepthPyramid::DepthPyramid(const Device& device, GpuMemory& memory, DescriptorHeap& descriptors, UINT width, UINT height)
    : depthWidth_(width), depthHeight_(height), width_(std::bit_floor(width)), height_(std::bit_floor(height)),
      levelCount_(static_cast<UINT>(std::bit_width(std::max(width_, height_)))),
      rootSignature_(CreateReduceRootSignature(device)),
      pipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"DepthReduce.cso"), L"Depth Reduce PSO")),
      views_(descriptors.Allocate(levelCount_))
{
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = width_,
        .Height = height_,
        .DepthOrArraySize = 1,
        .MipLevels = static_cast<UINT16>(levelCount_),
        .Format = DXGI_FORMAT_R32_FLOAT,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    // 書くときも読むときもUAVなので、並べ方は最後まで変えない。
    texture_ = GpuResource(device, memory, desc, ComputeWrite.layout, nullptr, L"Depth Pyramid");
    for (UINT level = 0; level < levelCount_; ++level)
    {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC view{
            .Format = DXGI_FORMAT_R32_FLOAT,
            .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipSlice = level},
        };
        device.Get()->CreateUnorderedAccessView(texture_.Get(), nullptr, &view, views_.Cpu(level));
    }
}

void DepthPyramid::Build(ID3D12GraphicsCommandList7* list, UINT depth) const
{
    list->SetComputeRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    ReduceConstants constants{.sourceWidth = depthWidth_, .sourceHeight = depthHeight_, .source = depth, .isDepth = 1};
    for (UINT level = 0; level < levelCount_; ++level)
    {
        constants.outputWidth = std::max(width_ >> level, 1u);
        constants.outputHeight = std::max(height_ >> level, 1u);
        constants.output = views_.Index(level);
        list->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(UINT), &constants, 0);
        list->Dispatch((constants.outputWidth + GroupSize - 1) / GroupSize,
                       (constants.outputHeight + GroupSize - 1) / GroupSize, 1);
        // この段を書き終えてから、次の段か、間引きの材料として読ませる。
        TextureBarrier(list, texture_.Get(), ComputeWrite, ComputeWrite, level);
        constants.sourceWidth = constants.outputWidth;
        constants.sourceHeight = constants.outputHeight;
        constants.source = constants.output;
        constants.isDepth = 0;
    }
}
