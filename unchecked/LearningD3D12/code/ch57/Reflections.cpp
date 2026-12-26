#include "Reflections.h"

#include "Barrier.h"
#include "Buffer.h"
#include "Pipeline.h"
#include "Shader.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// Reflections.hlslのReflectionConstantsと、同じ順に並べる。
struct ReflectionConstants
{
    Float3 right;
    UINT color;
    Float3 up;
    UINT depth;
    Float3 forward;
    UINT surface;
    UINT reflectance;
    float pixelAngle;
    UINT countsWaves;
};

// ルート引数の番号。
enum Parameter : UINT
{
    FrameParameter,
    ViewParameter,
    ObjectsParameter,
    VerticesParameter,
    MeshesParameter,
    IndicesParameter,
    WavesParameter,
    ParameterCount,
};

// Payloadの大きさ。4バイトの値が5つ。
constexpr UINT PayloadSize = 20;

// 映り込みを追う回数。Reflections.hlslのMaxDepthと同じ。
constexpr UINT MaxDepth = 2;

// シェーダーテーブルの並び方。1つの札は32バイトで、種類ごとの先頭は、64の倍数に置く。
constexpr UINT RecordSize = D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES;
constexpr UINT64 TableAlignment = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT; // 64
constexpr std::array RayGenerations{L"RayGeneration", L"RayGenerationInTwoSteps", L"RayGenerationByHit",
                                    L"RayGenerationByImage", L"RayGenerationBush"}; // 最後のほかは、TraceOrderの順
constexpr UINT BushRayGeneration = static_cast<UINT>(TraceOrder::Count);
static_assert(RayGenerations.size() == BushRayGeneration + 1);
constexpr UINT64 MissOffset = TableAlignment * RayGenerations.size(); // レイ生成の札は、どれも種類の先頭になる
constexpr UINT64 HitOffset = MissOffset + TableAlignment;
constexpr std::array<const wchar_t*, 3> HitGroups{L"SurfaceGroup", L"MirrorGroup", L"BushGroup"}; // RaySceneのHitGroupの順
constexpr UINT64 TableSize = HitOffset + RecordSize * HitGroups.size();
static_assert(RecordSize % D3D12_RAYTRACING_SHADER_RECORD_BYTE_ALIGNMENT == 0);

ComPtr<ID3D12RootSignature> CreateReflectionRootSignature(const Device& device)
{
    std::array<D3D12_ROOT_PARAMETER1, ParameterCount> parameters{};
    parameters[FrameParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 1}};
    parameters[ViewParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 2}};
    for (UINT i = ObjectsParameter; i <= IndicesParameter; ++i)
    {
        // register(t1)から(t4)まで
        parameters[i] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV,
                         .Descriptor = {.ShaderRegister = 1 + i - ObjectsParameter}};
    }
    parameters[WavesParameter] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0}};
    const std::array<D3D12_STATIC_SAMPLER_DESC, 3> samplers{{
        {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 0, // register(s0)
        },
        {
            // 影をシャドウマップで調べるときに使う。MeshRendererと同じ設定。
            .Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER,
            .ComparisonFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL,
            .BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 1, // register(s1)
        },
        {
            .Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
            .MaxLOD = D3D12_FLOAT32_MAX,
            .ShaderRegister = 2, // register(s2)
        },
    }};
    return CreateRootSignature(device,
                               {.NumParameters = ParameterCount,
                                .pParameters = parameters.data(),
                                .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                .pStaticSamplers = samplers.data(),
                                .Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED},
                               L"Reflection Root Signature");
}

ComPtr<ID3D12StateObject> CreateReflectionPipeline(const Device& device, ID3D12RootSignature* rootSignature)
{
    // 1. ライブラリーの中の、使う関数。
    const std::vector<std::byte> shader = LoadShader(L"Reflections.cso");
    std::vector<D3D12_EXPORT_DESC> exports{
        {.Name = L"Miss"}, {.Name = L"HitSurface"}, {.Name = L"HitMirror"}, {.Name = L"HitBush"}, {.Name = L"TestLeaf"}};
    for (const wchar_t* const name : RayGenerations)
    {
        exports.push_back({.Name = name});
    }
    const D3D12_DXIL_LIBRARY_DESC library{
        .DXILLibrary = {.pShaderBytecode = shader.data(), .BytecodeLength = shader.size()},
        .NumExports = static_cast<UINT>(exports.size()),
        .pExports = exports.data(),
    };
    // 2. 三角形に当たったときに動く物の組。
    const D3D12_HIT_GROUP_DESC surface{
        .HitGroupExport = HitGroups[0],
        .Type = D3D12_HIT_GROUP_TYPE_TRIANGLES,
        .ClosestHitShaderImport = L"HitSurface",
    };
    const D3D12_HIT_GROUP_DESC mirror{
        .HitGroupExport = HitGroups[1],
        .Type = D3D12_HIT_GROUP_TYPE_TRIANGLES,
        .ClosestHitShaderImport = L"HitMirror",
    };
    const D3D12_HIT_GROUP_DESC bush{
        .HitGroupExport = HitGroups[2],
        .Type = D3D12_HIT_GROUP_TYPE_TRIANGLES,
        .AnyHitShaderImport = L"TestLeaf",
        .ClosestHitShaderImport = L"HitBush",
    };
    // 3. 受け渡す値の大きさと、レイの深さ。どちらも、必要な分だけにする。
    const D3D12_RAYTRACING_SHADER_CONFIG shaderConfig{
        .MaxPayloadSizeInBytes = PayloadSize,
        .MaxAttributeSizeInBytes = 2 * sizeof(float), // 三角形の中の位置
    };
    const D3D12_RAYTRACING_PIPELINE_CONFIG1 pipelineConfig{
        .MaxTraceRecursionDepth = MaxDepth,
        .Flags = D3D12_RAYTRACING_PIPELINE_FLAG_SKIP_PROCEDURAL_PRIMITIVES |
                 D3D12_RAYTRACING_PIPELINE_FLAG_ALLOW_OPACITY_MICROMAPS,
    };
    const D3D12_GLOBAL_ROOT_SIGNATURE global{rootSignature};

    const std::array<D3D12_STATE_SUBOBJECT, 7> subobjects{{
        {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &library},
        {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &surface},
        {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &mirror},
        {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &bush},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shaderConfig},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1, &pipelineConfig},
        {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &global},
    }};
    const D3D12_STATE_OBJECT_DESC desc{
        .Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE,
        .NumSubobjects = static_cast<UINT>(subobjects.size()),
        .pSubobjects = subobjects.data(),
    };
    ComPtr<ID3D12StateObject> pipeline;
    device.Check(device.Get()->CreateStateObject(&desc, IID_PPV_ARGS(&pipeline)), "CreateStateObject");
    device.Check(pipeline->SetName(L"Reflection Pipeline"), "ID3D12StateObject::SetName");
    return pipeline;
}

// シェーダーの番号札を並べる。どの札を使うかは、レイと、当たった物が決める。
std::vector<std::byte> MakeShaderTable(const Device& device, ID3D12StateObject* pipeline)
{
    ComPtr<ID3D12StateObjectProperties> properties;
    device.Check(pipeline->QueryInterface(IID_PPV_ARGS(&properties)), "QueryInterface(ID3D12StateObjectProperties)");
    std::vector<std::byte> table(TableSize);
    const auto put = [&](UINT64 offset, const wchar_t* name)
    { std::memcpy(table.data() + offset, properties->GetShaderIdentifier(name), RecordSize); };
    for (std::size_t i = 0; i < RayGenerations.size(); ++i)
    {
        put(TableAlignment * i, RayGenerations[i]);
    }
    put(MissOffset, L"Miss");
    for (std::size_t i = 0; i < HitGroups.size(); ++i)
    {
        put(HitOffset + RecordSize * i, HitGroups[i]);
    }
    return table;
}
} // namespace

const char* ToText(TraceOrder order)
{
    switch (order)
    {
    case TraceOrder::Together: return "続けて行う";
    case TraceOrder::TwoSteps: return "2つに分ける";
    case TraceOrder::ByHit: return "シェーダーごとに並べ替える";
    case TraceOrder::ByImage: return "シェーダーと画像ごとに並べ替える";
    default: return "不明";
    }
}

Reflections::Reflections(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands)
    : rootSignature_(CreateReflectionRootSignature(device)),
      pipeline_(CreateReflectionPipeline(device, rootSignature_.Get())),
      shaderTable_(CreateStaticBuffer(device, memory, queue, commands, MakeShaderTable(device, pipeline_.Get()),
                                      L"Reflection Shader Table")),
      waves_(CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(WaveCounts), L"Wave Counts",
                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)),
      zeros_(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, sizeof(WaveCounts), L"Wave Zeros")),
      readback_(CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizeof(WaveCounts) * FrameRing::Count,
                             L"Wave Counts Readback"))
{
    void* data = nullptr;
    const D3D12_RANGE none{};
    device.Check(zeros_->Map(0, &none, &data), "ID3D12Resource::Map");
    std::memset(data, 0, sizeof(WaveCounts));
    device.Check(readback_->Map(0, nullptr, &data), "ID3D12Resource::Map");
    results_ = static_cast<const WaveCounts*>(data);
}

void Reflections::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    ++frameCount_;
    if (written_[frame_])
    {
        latest_ = results_[frame_];
        written_[frame_] = false;
    }
}

void Reflections::CopyWaves(ID3D12GraphicsCommandList7* list)
{
    if (frameCount_ % CountInterval != 0)
    {
        return;
    }
    BufferBarrier(list, waves_.Get(), RayTracingWrite, CopySource);
    list->CopyBufferRegion(readback_.Get(), sizeof(WaveCounts) * frame_, waves_.Get(), 0, sizeof(WaveCounts));
    BufferBarrier(list, waves_.Get(), CopySource, CopyDestination);
    list->CopyBufferRegion(waves_.Get(), 0, zeros_.Get(), 0, sizeof(WaveCounts)); // 次に数えるときのために、0へ戻す
    BufferBarrier(list, waves_.Get(), CopyDestination, RayTracingWrite);
    written_[frame_] = true;
}

D3D12_GPU_VIRTUAL_ADDRESS Reflections::WriteView(UploadRing& uploads, const Camera& camera, float fovY, UINT width,
                                                 UINT height, const Textures& textures) const
{
    const float top = std::tan(fovY / 2.0f); // 距離1の所で、画面の中央から上端まで
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const Float4x4 rotation = camera.Rotation();
    return uploads.Write(ReflectionConstants{
        .right = TransformDirection({top * aspect, 0.0f, 0.0f}, rotation),
        .color = textures.color.OutputIndex(),
        .up = TransformDirection({0.0f, top, 0.0f}, rotation),
        .depth = textures.depth.Index(),
        .forward = camera.Forward(),
        .surface = textures.surface.Index(),
        .reflectance = textures.reflectance.Index(),
        .pixelAngle = 2.0f * top / static_cast<float>(height),
        .countsWaves = frameCount_ % CountInterval == 0 ? 1u : 0u,
    });
}

void Reflections::Draw(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry,
                       const MeshRenderer::Input& input, D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height,
                       TraceOrder order) const
{
    Dispatch(list, geometry, input, view, width, height, static_cast<UINT>(order));
}

void Reflections::DrawBushes(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry,
                             const MeshRenderer::Input& input, D3D12_GPU_VIRTUAL_ADDRESS view, UINT width,
                             UINT height) const
{
    Dispatch(list, geometry, input, view, width, height, BushRayGeneration);
}

void Reflections::Dispatch(ID3D12GraphicsCommandList10* list, const GeometryPool& geometry,
                           const MeshRenderer::Input& input, D3D12_GPU_VIRTUAL_ADDRESS view, UINT width, UINT height,
                           UINT rayGeneration) const
{
    list->SetComputeRootSignature(rootSignature_.Get()); // レイの設定は、コンピュートと同じ場所に入る
    list->SetPipelineState1(pipeline_.Get());
    list->SetComputeRootConstantBufferView(FrameParameter, input.frame);
    list->SetComputeRootConstantBufferView(ViewParameter, view);
    list->SetComputeRootShaderResourceView(ObjectsParameter, input.objects);
    list->SetComputeRootShaderResourceView(VerticesParameter, geometry.Vertices());
    list->SetComputeRootShaderResourceView(MeshesParameter, geometry.Infos());
    list->SetComputeRootShaderResourceView(IndicesParameter, geometry.Indices());

    list->SetComputeRootUnorderedAccessView(WavesParameter, waves_->GetGPUVirtualAddress());

    const D3D12_GPU_VIRTUAL_ADDRESS table = shaderTable_->GetGPUVirtualAddress();
    const D3D12_DISPATCH_RAYS_DESC desc{
        .RayGenerationShaderRecord = {table + TableAlignment * rayGeneration, RecordSize},
        .MissShaderTable = {table + MissOffset, RecordSize, RecordSize},
        .HitGroupTable = {table + HitOffset, RecordSize * HitGroups.size(), RecordSize},
        .Width = width,
        .Height = height,
        .Depth = 1,
    };
    list->DispatchRays(&desc);
}
