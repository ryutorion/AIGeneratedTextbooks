#include "SkyRenderer.h"

#include "Pipeline.h"
#include "Shader.h"

#include <array>
#include <cmath>
#include <span>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// SkyPS.hlslのSkyConstantsと、同じ順に並べる。
struct SkyConstants
{
    Float4 right;
    Float4 up;
    Float4 forward;
    Float4 toSun;
};

ComPtr<ID3D12RootSignature> CreateSkyRootSignature(const Device& device)
{
    const D3D12_DESCRIPTOR_RANGE1 sky{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1};
    const std::array<D3D12_ROOT_PARAMETER1, 2> parameters{{
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS,
            .Constants = {.Num32BitValues = sizeof(SkyConstants) / sizeof(float)},
        },
        {
            .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
            .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &sky},
            .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
        },
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler{
        .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        .MaxLOD = D3D12_FLOAT32_MAX,
        .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL,
    };
    return CreateRootSignature(device,
                               {.NumParameters = static_cast<UINT>(parameters.size()),
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = 1,
                                .pStaticSamplers = &sampler},
                               L"Sky Root Signature");
}
} // namespace

SkyRenderer::SkyRenderer(const Device& device, DXGI_FORMAT renderTargetFormat, DXGI_FORMAT depthFormat)
    : rootSignature_(CreateSkyRootSignature(device))
{
    const std::vector<std::byte> vertexShader = LoadShader(L"FullscreenVS.cso");
    const std::vector<std::byte> pixelShader = LoadShader(L"SkyPS.cso");
    pipeline_ = CreateGraphicsPipeline(
        device,
        {.rootSignature = rootSignature_.Get(),
         .vertexShader = vertexShader,
         .pixelShader = pixelShader,
         .renderTargetFormats = std::span(&renderTargetFormat, 1),
         .depthFormat = depthFormat,
         .depthComparison = D3D12_COMPARISON_FUNC_GREATER_EQUAL}, // 三角形の奥行きは0。消去した値と同じ所だけに描く
        L"Sky Background PSO");
}

void SkyRenderer::Draw(ID3D12GraphicsCommandList* list, const Camera& camera, float fovY, float aspect,
                       D3D12_GPU_DESCRIPTOR_HANDLE sky, const Float3& toSun) const
{
    const float height = std::tan(fovY / 2.0f); // 距離1の所で、画面の中央から上端まで
    const Float4x4 rotation = camera.Rotation();
    const Float3 right = TransformDirection({height * aspect, 0.0f, 0.0f}, rotation);
    const Float3 up = TransformDirection({0.0f, height, 0.0f}, rotation);
    const Float3 forward = camera.Forward();
    const SkyConstants constants{{right.x, right.y, right.z, 0.0f},
                                 {up.x, up.y, up.z, 0.0f},
                                 {forward.x, forward.y, forward.z, 0.0f},
                                 {toSun.x, toSun.y, toSun.z, 0.0f}};

    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetGraphicsRoot32BitConstants(0, sizeof(constants) / sizeof(float), &constants, 0);
    list->SetGraphicsRootDescriptorTable(1, sky);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}
