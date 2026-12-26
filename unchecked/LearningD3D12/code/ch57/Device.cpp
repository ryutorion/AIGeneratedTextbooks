#include "Device.h"

#include "Aftermath.h"
#include "CrashReport.h"
#include "DebugLayer.h"
#include "DumpFile.h"
#include "Error.h"
#include "Log.h"
#include "Text.h"

#include <format>
#include <iterator>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr D3D_FEATURE_LEVEL MinimumFeatureLevel = D3D_FEATURE_LEVEL_12_0;
constexpr UINT VendorNvidia = 0x10DE;

// 大きさの指定と失敗の検査を1か所にまとめる。whereは、呼び出した行を残すため。
template <typename T>
void Query(ID3D12Device16* device, D3D12_FEATURE feature, T& data,
           const std::source_location& where = std::source_location::current())
{
    ThrowIfFailed(device->CheckFeatureSupport1(feature, &data, sizeof(data), D3D12_SDK_VERSION),
                  "CheckFeatureSupport1", where);
}

void PrintAdapter(UINT index, IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& desc, std::string_view result)
{
    // ドライバーの版は、16ビットずつ4つの数に分かれている。
    LARGE_INTEGER version{};
    ThrowIfFailed(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version), "CheckInterfaceSupport");
    Log("GPU {}         : {} ({} MiB, ドライバー {}.{}.{}.{}) {}", index, ToUtf8(desc.Description),
        desc.DedicatedVideoMemory / (1024 * 1024), HIWORD(version.HighPart), LOWORD(version.HighPart),
        HIWORD(version.LowPart), LOWORD(version.LowPart), result);
}
} // namespace

Device::Device(const DeviceOptions& options)
{
    if constexpr (UseDebugLayer)
    {
        EnableDebugLayer();
    }
    if (options.dred)
    {
        EnableDred();
    }
    if (options.aftermath)
    {
        EnableAftermath();
    }
    ThrowIfFailed(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)), "CreateDXGIFactory2");
    SelectAdapter();
    ThrowIfFailed(D3D12CreateDevice(adapter_.Get(), MinimumFeatureLevel, IID_PPV_ARGS(&device_)), "D3D12CreateDevice");
    const bool usesAftermath = StartAftermath(device_.Get());
    if constexpr (UseDebugLayer)
    {
        debugCookie_ = StartDebugMessages(device_.Get());
    }
    ThrowIfFailed(device_->SetName(L"Main Device"), "ID3D12Device::SetName");
    QueryFeatures();
    RequireFeatures();
    if (!usesAftermath) // 両方を設定すると、デバイスが失われる（ドライバー621.47）
    {
        StartDumpFile(device_.Get(), features_.dumpFile, options.dump);
    }
}

Device::~Device()
{
    if constexpr (UseDebugLayer)
    {
        ComPtr<ID3D12DebugDevice> debug;
        if (SUCCEEDED(device_.As(&debug)))
        {
            device_.Reset();
            FinishDebugLayer(debug.Get(), debugCookie_);
        }
    }
}

void Device::Check(HRESULT hr, std::string_view api, const std::source_location& where) const
{
    if (SUCCEEDED(hr))
    {
        return;
    }
    if (FAILED(device_->GetDeviceRemovedReason()))
    {
        ReportDeviceRemoved(device_.Get());
    }
    ThrowError(hr, api, where);
}

void Device::CheckRemoved(const std::source_location& where) const
{
    Check(device_->GetDeviceRemovedReason(), "GetDeviceRemovedReason", where);
}

bool Device::DisableShaderCaches() const
{
    // 開発者モードでなければ、失敗が返る。CLEARは、ほかのアプリの分も消すおそれがあるので使わない。
    return SUCCEEDED(device_->ShaderCacheControl(D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CACHE_FOR_DRIVER |
                                                     D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CONVERSIONS |
                                                     D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_DRIVER_MANAGED,
                                                 D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE));
}

bool Device::HoldClocks() const
{
    // 開発者モードでないときに頼むと、デバイスが失われる。先に設定を読む。
    DWORD enabled = 0;
    DWORD size = sizeof(enabled);
    const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE,
                                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock",
                                        L"AllowDevelopmentWithoutDevLicense", RRF_RT_REG_DWORD, nullptr, &enabled, &size);
    if (status != ERROR_SUCCESS || enabled == 0)
    {
        return false;
    }
    Check(device_->SetStablePowerState(TRUE), "ID3D12Device::SetStablePowerState");
    return true;
}

Device::VideoMemory Device::QueryVideoMemory() const
{
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    Check(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info), "QueryVideoMemoryInfo");
    return {.usage = info.CurrentUsage, .budget = info.Budget};
}

void Device::SelectAdapter()
{
    ComPtr<IDXGIAdapter3> candidate;
    for (UINT index = 0;; ++index)
    {
        const HRESULT found = factory_->EnumAdapterByGpuPreference(index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                   IID_PPV_ARGS(&candidate));
        if (found == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        ThrowIfFailed(found, "EnumAdapterByGpuPreference");

        DXGI_ADAPTER_DESC1 desc{};
        ThrowIfFailed(candidate->GetDesc1(&desc), "IDXGIAdapter1::GetDesc1");

        std::string result = "候補";
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            result = "対象外: CPUで動くソフトウェア実装";
        }
        else if (desc.VendorId != VendorNvidia)
        {
            result = "対象外: NVIDIA製ではない";
        }
        else if (const HRESULT hr =
                     D3D12CreateDevice(candidate.Get(), MinimumFeatureLevel, __uuidof(ID3D12Device), nullptr);
                 FAILED(hr))
        {
            result = std::format("対象外: デバイスを作れない (HRESULT=0x{:08X})", static_cast<unsigned>(hr));
        }
        else if (!adapter_)
        {
            adapter_ = candidate;
            result = "使用する";
        }
        PrintAdapter(index, candidate.Get(), desc, result);
    }
    if (!adapter_)
    {
        throw std::runtime_error("本書の条件を満たすGPUが見つかりません");
    }
}

void Device::QueryFeatures()
{
    constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_2};
    D3D12_FEATURE_DATA_FEATURE_LEVELS featureLevels{
        .NumFeatureLevels = static_cast<UINT>(std::size(levels)),
        .pFeatureLevelsRequested = levels,
    };
    Query(device_.Get(), D3D12_FEATURE_FEATURE_LEVELS, featureLevels);
    features_.featureLevel = featureLevels.MaxSupportedFeatureLevel;

    // 入力も兼ねる。アプリが知っている最大の版を入れて呼ぶ。
    D3D12_FEATURE_DATA_SHADER_MODEL shaderModel{.HighestShaderModel = D3D_HIGHEST_SHADER_MODEL};
    Query(device_.Get(), D3D12_FEATURE_SHADER_MODEL, shaderModel);
    features_.shaderModel = shaderModel.HighestShaderModel;

    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS, options);
    features_.heapTier = options.ResourceHeapTier;
    features_.tiledResourcesTier = options.TiledResourcesTier;
    features_.bindingTier = options.ResourceBindingTier;
    features_.typedUavLoad = options.TypedUAVLoadAdditionalFormats;

    D3D12_FEATURE_DATA_D3D12_OPTIONS1 options1{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS1, options1);
    features_.waveOps = options1.WaveOps;
    features_.waveLaneCount = options1.WaveLaneCountMin;

    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS5, options5);
    features_.raytracingTier = options5.RaytracingTier;

    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS7, options7);
    features_.meshShaderTier = options7.MeshShaderTier;

    D3D12_FEATURE_DATA_D3D12_OPTIONS9 options9{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS9, options9);
    features_.meshShaderCounts = options9.MeshShaderPipelineStatsSupported;

    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options12{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS12, options12);
    features_.enhancedBarriers = options12.EnhancedBarriersSupported;

    D3D12_FEATURE_DATA_D3D12_OPTIONS21 options21{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS21, options21);
    features_.workGraphs = options21.WorkGraphsTier >= D3D12_WORK_GRAPHS_TIER_1_0;

    D3D12_FEATURE_DATA_D3D12_OPTIONS22 options22{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS22, options22);
    features_.actuallyReorders = options22.ShaderExecutionReorderingActuallyReorders;

    D3D12_FEATURE_DATA_ARCHITECTURE1 architecture{.NodeIndex = 0};
    Query(device_.Get(), D3D12_FEATURE_ARCHITECTURE1, architecture);
    features_.uma = architecture.UMA;

    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options16{};
    Query(device_.Get(), D3D12_FEATURE_D3D12_OPTIONS16, options16);
    features_.gpuUploadHeap = options16.GPUUploadHeapSupported;

    Query(device_.Get(), D3D12_FEATURE_DUMP_FILE, features_.dumpFile);

    D3D12_FEATURE_DATA_DEBUG_BREAK debugBreak{};
    Query(device_.Get(), D3D12_FEATURE_DEBUG_BREAK, debugBreak);
    features_.debugBreakHalt = debugBreak.HaltSupported;

    const auto level = static_cast<unsigned>(features_.featureLevel);
    const auto model = static_cast<unsigned>(features_.shaderModel);
    const auto raytracing = static_cast<unsigned>(features_.raytracingTier);
    const auto mesh = static_cast<unsigned>(features_.meshShaderTier);
    Log("機能レベル    : {}_{}", level >> 12, (level >> 8) & 0xF);
    Log("Shader Model  : {}.{}", model >> 4, model & 0xF);
    Log("ウェーブ      : {}、幅{}〜{}、レーンの合計 {}", features_.waveOps ? "対応" : "非対応", options1.WaveLaneCountMin,
        options1.WaveLaneCountMax, options1.TotalLaneCount);
    Log("DXR Tier      : {}.{}", raytracing / 10, raytracing % 10);
    Log("Mesh Tier     : {}.{}", mesh / 10, mesh % 10);
    Log("Enhanced Barriers: {}", features_.enhancedBarriers ? "対応" : "非対応");
    Log("メモリの構成  : {}、GPUアップロードヒープ {}", features_.uma ? "CPUと共有" : "VRAMが独立",
        features_.gpuUploadHeap ? "対応" : "非対応");
    Log("ヒープのTier  : {}", static_cast<int>(features_.heapTier));
    Log("Dump Files    : OS {}、ドライバー Tier {} (オプション 0x{:X})",
        features_.dumpFile.SupportedByOS ? "対応" : "非対応", static_cast<int>(features_.dumpFile.DumpFileDriverTier),
        features_.dumpFile.DumpFileDriverOptionsMask);
    Log("DebugBreak    : 停止 {}", features_.debugBreakHalt ? "対応" : "非対応");
}

void Device::RequireFeatures() const
{
    if (!features_.enhancedBarriers)
    {
        throw std::runtime_error("Enhanced Barriersに対応していません。GPUドライバーを更新してください");
    }
    if (features_.shaderModel < D3D_SHADER_MODEL_6_6)
    {
        throw std::runtime_error("シェーダーモデル6.6に対応していません。GPUドライバーを更新してください");
    }
    if (features_.heapTier < D3D12_RESOURCE_HEAP_TIER_2)
    {
        throw std::runtime_error("1つのヒープに、バッファーとテクスチャを混ぜて置けません");
    }
    if (features_.tiledResourcesTier < D3D12_TILED_RESOURCES_TIER_2)
    {
        throw std::runtime_error("予約リソースのTier 2に対応していません");
    }
    if (features_.bindingTier < D3D12_RESOURCE_BINDING_TIER_3)
    {
        throw std::runtime_error("ディスクリプタヒープを、番号で直接読めません");
    }
    if (features_.shaderModel < D3D_SHADER_MODEL_6_9)
    {
        throw std::runtime_error("シェーダーモデル6.9に対応していません。GPUドライバーを更新してください");
    }
    if (features_.raytracingTier < D3D12_RAYTRACING_TIER_1_2)
    {
        throw std::runtime_error("レイトレーシングのTier 1.2に対応していません。GPUドライバーを更新してください");
    }
    if (features_.meshShaderTier < D3D12_MESH_SHADER_TIER_1 || !features_.meshShaderCounts)
    {
        throw std::runtime_error("メッシュシェーダーに対応していません。GPUドライバーを更新してください");
    }
    if (!features_.typedUavLoad)
    {
        throw std::runtime_error("シェーダーが書く画像を、そのまま読めません");
    }
    if (!features_.waveOps)
    {
        throw std::runtime_error("ウェーブの命令に対応していません。GPUドライバーを更新してください");
    }
}
