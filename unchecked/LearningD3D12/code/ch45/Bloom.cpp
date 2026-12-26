#include "Bloom.h"

#include "Barrier.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>
#include <array>
#include <format>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 8; // 各シェーダーのnumthreadsと同じ
constexpr UINT LevelCount = 6; // 最後の段の1画素は、シーンの64画素分
constexpr DXGI_FORMAT ColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// Bloom.hlsliのBloomConstantsと、同じ順に並べる。
struct BloomConstants
{
    UINT width;
    UINT height;
    UINT vertical;
    float coarseAmount;
};

ComPtr<ID3D12RootSignature> CreateBloomRootSignature(const Device& device)
{
    const D3D12_DESCRIPTOR_RANGE1 source{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, // 番地を設定した後で、中身を描くことがある
    };
    D3D12_DESCRIPTOR_RANGE1 coarse = source;
    coarse.BaseShaderRegister = 1; // register(t1)
    const D3D12_DESCRIPTOR_RANGE1 output{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1};
    const std::array<D3D12_ROOT_PARAMETER1, 4> parameters{{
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
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &coarse},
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
    : rootSignature_(CreateBloomRootSignature(device)),
      downPipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BloomDown.cso"), L"Bloom Down PSO")),
      blurPipeline_(CreateComputePipeline(device, rootSignature_.Get(), LoadShader(L"BloomBlur.cso"), L"Bloom Blur PSO")),
      levels_(LevelCount)
{
    for (UINT i = 0; i < LevelCount; ++i)
    {
        Level& level = levels_[i];
        level.width = std::max(width >> (i + 1), 1u);
        level.height = std::max(height >> (i + 1), 1u);
        for (const wchar_t side : {L'A', L'B'})
        {
            const RenderTexture::Desc desc{level.width, level.height, RenderTexture::Kind::Compute, ColorFormat};
            level.images.emplace_back(device, descriptors, desc, std::format(L"Bloom {}{}", i, side).c_str());
        }
    }
    levels_[0].images[0].PlaceAlone(device);
}

void Bloom::AddPass(RenderGraph& graph, ID3D12PipelineState* pipeline, const Level& level, const Input& source,
                    const Input* coarse, const Output& output, bool vertical) const
{
    const auto record = [=, this, coarseView = coarse ? coarse->view : source.view, &level,
                         amount = coarse ? 0.8f : 0.0f](ID3D12GraphicsCommandList10* list)
    {
        const BloomConstants constants{level.width, level.height, vertical ? 1u : 0u, amount};
        list->SetComputeRootSignature(rootSignature_.Get());
        list->SetPipelineState(pipeline);
        list->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(UINT), &constants, 0);
        list->SetComputeRootDescriptorTable(1, source.view);
        list->SetComputeRootDescriptorTable(2, coarseView); // 混ぜないときも、シェーダーは読む
        list->SetComputeRootDescriptorTable(3, output.image->Output());
        list->Dispatch((level.width + GroupSize - 1) / GroupSize, (level.height + GroupSize - 1) / GroupSize, 1);
    };
    if (coarse)
    {
        graph.AddPass("ブルーム",
                      {{source.texture, ComputeRead}, {coarse->texture, ComputeRead}, {output.texture, ComputeWrite}},
                      record);
    }
    else
    {
        graph.AddPass("ブルーム", {{source.texture, ComputeRead}, {output.texture, ComputeWrite}}, record);
    }
}

void Bloom::AddPasses(RenderGraph& graph, RenderGraph::TextureId scene, D3D12_GPU_DESCRIPTOR_HANDLE sceneView)
{
    std::vector<std::array<RenderGraph::TextureId, 2>> ids;
    for (Level& level : levels_)
    {
        // 結果だけは、別のキューやパスが後で読むので、フレームの間ずっと残す。
        const bool isResult = &level == &levels_.front();
        ids.push_back({isResult ? graph.Import(level.images[0].Get(), ComputeRead, true) : graph.Use(level.images[0]),
                       graph.Use(level.images[1])});
    }
    const auto input = [&](std::size_t level, std::size_t image) -> Input
    { return {ids[level][image], levels_[level].images[image].View()}; };
    const auto output = [&](std::size_t level, std::size_t image) -> Output
    { return {ids[level][image], &levels_[level].images[image]}; };

    // 細かい段から粗い段へ、縮めていく。
    for (std::size_t i = 0; i < levels_.size(); ++i)
    {
        const Input source = i == 0 ? Input{scene, sceneView} : input(i - 1, 0);
        AddPass(graph, downPipeline_.Get(), levels_[i], source, nullptr, output(i, 0), false);
    }
    // 粗い段から細かい段へ、ぼかしながら重ねていく。
    for (std::size_t i = levels_.size(); i-- > 0;)
    {
        const bool coarsest = i + 1 == levels_.size();
        const Input coarse = coarsest ? Input{} : input(i + 1, 0);
        AddPass(graph, blurPipeline_.Get(), levels_[i], input(i, 0), nullptr, output(i, 1), false);
        AddPass(graph, blurPipeline_.Get(), levels_[i], input(i, 1), coarsest ? nullptr : &coarse, output(i, 0), true);
    }
}
