#include "EnvironmentLight.h"

#include "Barrier.h"
#include "Log.h"
#include "Pipeline.h"
#include "Shader.h"

#include <algorithm>
#include <array>
#include <chrono>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 8; // 各シェーダーのnumthreadsと同じ
constexpr UINT FaceCount = 6;
constexpr DXGI_FORMAT ColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr UINT SkySize = 512;
constexpr UINT IrradianceSize = 16; // なだらかなので、小さくてよい
constexpr UINT SpecularSize = 256;  // 7段目で4になる
constexpr UINT BrdfTableSize = 64;

// コンピュートシェーダーで書けるテクスチャを作る。layersが6なら、キューブマップに使える。
ComPtr<ID3D12Resource> CreateOutput(const Device& device, UINT size, UINT16 layers, UINT16 mipLevels,
                                    DXGI_FORMAT format, const wchar_t* name)
{
    const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC1 desc{
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = size,
        .Height = size,
        .DepthOrArraySize = layers,
        .MipLevels = mipLevels,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN, // 並べ方は、GPUとドライバーに任せる
        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
    };
    ComPtr<ID3D12Resource> texture;
    device.Check(device.Get()->CreateCommittedResource3(&heap, D3D12_HEAP_FLAG_NONE, &desc, ComputeWrite.layout,
                                                        nullptr, nullptr, 0, nullptr, IID_PPV_ARGS(&texture)),
                 "CreateCommittedResource3");
    device.Check(texture->SetName(name), "ID3D12Resource::SetName");
    return texture;
}

// 6面を、向きで読むビュー。
void CreateCubeView(const Device& device, ID3D12Resource* texture, D3D12_CPU_DESCRIPTOR_HANDLE handle)
{
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = desc.Format,
        .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .TextureCube = {.MipLevels = desc.MipLevels},
    };
    device.Get()->CreateShaderResourceView(texture, &view, handle);
}

// 1つの段を、面の番号と位置で書くビュー。
void CreateOutputView(const Device& device, ID3D12Resource* texture, UINT mip, D3D12_CPU_DESCRIPTOR_HANDLE handle)
{
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view{
        .Format = desc.Format,
        .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY,
        .Texture2DArray = {.MipSlice = mip, .ArraySize = desc.DepthOrArraySize},
    };
    device.Get()->CreateUnorderedAccessView(texture, nullptr, &view, handle);
}

// b0に書く大きさと粗さ、t0に空、u0に書き込み先。
ComPtr<ID3D12RootSignature> CreateEnvironmentRootSignature(const Device& device)
{
    const D3D12_DESCRIPTOR_RANGE1 sky{
        .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
        .NumDescriptors = 1,
        .Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, // 番地を設定した後で、中身を描くことがある
    };
    const D3D12_DESCRIPTOR_RANGE1 output{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 1};
    const std::array<D3D12_ROOT_PARAMETER1, 3> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = 2},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &sky},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &output},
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
                               L"Environment Root Signature");
}
} // namespace

EnvironmentLight::EnvironmentLight(const Device& device, CommandQueue& queue, CommandContext& commands,
                                   DescriptorHeap& descriptors)
    : sky_(CreateOutput(device, SkySize, FaceCount, 1, ColorFormat, L"Sky Cube")),
      irradiance_(CreateOutput(device, IrradianceSize, FaceCount, 1, ColorFormat, L"Irradiance Cube")),
      specular_(CreateOutput(device, SpecularSize, FaceCount, SpecularMipCount, ColorFormat, L"Specular Cube")),
      brdfTable_(CreateOutput(device, BrdfTableSize, 1, 1, DXGI_FORMAT_R16G16_FLOAT, L"BRDF Table")),
      views_(descriptors.Allocate(LightViewCount + 1))
{
    const auto start = std::chrono::steady_clock::now();
    CreateCubeView(device, sky_.Get(), views_.Cpu(LightViewCount));
    CreateCubeView(device, irradiance_.Get(), views_.Cpu(0));
    CreateCubeView(device, specular_.Get(), views_.Cpu(1));
    device.Get()->CreateShaderResourceView(brdfTable_.Get(), nullptr, views_.Cpu(2));

    const ComPtr<ID3D12RootSignature> rootSignature = CreateEnvironmentRootSignature(device);
    const ComPtr<ID3D12PipelineState> skyPipeline =
        CreateComputePipeline(device, rootSignature.Get(), LoadShader(L"SkyCube.cso"), L"Sky PSO");
    const ComPtr<ID3D12PipelineState> irradiancePipeline =
        CreateComputePipeline(device, rootSignature.Get(), LoadShader(L"IrradianceCube.cso"), L"Irradiance PSO");
    const ComPtr<ID3D12PipelineState> specularPipeline =
        CreateComputePipeline(device, rootSignature.Get(), LoadShader(L"SpecularCube.cso"), L"Specular PSO");
    const ComPtr<ID3D12PipelineState> tablePipeline =
        CreateComputePipeline(device, rootSignature.Get(), LoadShader(L"BrdfTable.cso"), L"BRDF Table PSO");
    const DescriptorRange outputs = descriptors.Allocate(3 + SpecularMipCount);

    ID3D12GraphicsCommandList10* const list = commands.Begin();
    ID3D12DescriptorHeap* heap = descriptors.Get();
    list->SetDescriptorHeaps(1, &heap);
    list->SetComputeRootSignature(rootSignature.Get());

    // textureの1つの段の、すべての面を書く。outputIndexは、outputsの中の番号。
    const auto dispatch = [&](ID3D12PipelineState* pipeline, ID3D12Resource* texture, UINT mip, UINT outputIndex,
                              float roughness)
    {
        CreateOutputView(device, texture, mip, outputs.Cpu(outputIndex));
        const D3D12_RESOURCE_DESC desc = texture->GetDesc();
        const UINT size = std::max(static_cast<UINT>(desc.Width) >> mip, 1u);
        list->SetPipelineState(pipeline);
        list->SetComputeRoot32BitConstants(0, 1, &size, 0);
        list->SetComputeRoot32BitConstants(0, 1, &roughness, 1);
        list->SetComputeRootDescriptorTable(2, outputs.Gpu(outputIndex));
        const UINT groups = (size + GroupSize - 1) / GroupSize;
        list->Dispatch(groups, groups, desc.DepthOrArraySize);
    };

    dispatch(skyPipeline.Get(), sky_.Get(), 0, 0, 0.0f);
    TextureBarrier(list, sky_.Get(), ComputeWrite, ComputeRead); // できた空を、材料として読む
    list->SetComputeRootDescriptorTable(1, SkyView());

    dispatch(irradiancePipeline.Get(), irradiance_.Get(), 0, 1, 0.0f);
    dispatch(tablePipeline.Get(), brdfTable_.Get(), 0, 2, 0.0f);
    for (UINT mip = 0; mip < SpecularMipCount; ++mip)
    {
        const float roughness = static_cast<float>(mip) / static_cast<float>(SpecularMipCount - 1);
        dispatch(specularPipeline.Get(), specular_.Get(), mip, 3 + mip, roughness);
    }
    TextureBarrier(list, irradiance_.Get(), ComputeWrite, PixelShaderRead);
    TextureBarrier(list, brdfTable_.Get(), ComputeWrite, PixelShaderRead);
    TextureBarrier(list, specular_.Get(), ComputeWrite, PixelShaderRead);
    TextureBarrier(list, sky_.Get(), ComputeRead, PixelShaderRead);

    queue.Wait(queue.Execute(commands.End())); // outputsとPSOを壊す前に、必ず待つ
    Log("環境光の準備  : {:.1f}ミリ秒",
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}
