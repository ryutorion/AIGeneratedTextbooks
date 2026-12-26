#include "Device.h"

#include "DebugLayer.h"
#include "Error.h"
#include "Text.h"

#include <format>
#include <print>
#include <stdexcept>
#include <string>
#include <string_view>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr D3D_FEATURE_LEVEL MinimumFeatureLevel = D3D_FEATURE_LEVEL_12_0;
constexpr UINT VendorNvidia = 0x10DE;

void PrintAdapter(UINT index, IDXGIAdapter1* adapter, const DXGI_ADAPTER_DESC1& desc, std::string_view result)
{
    // ドライバーの版は、16ビットずつ4つの数に分かれている。
    LARGE_INTEGER version{};
    ThrowIfFailed(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version), "CheckInterfaceSupport");
    std::println("GPU {}         : {} ({} MiB, ドライバー {}.{}.{}.{}) {}", index, ToUtf8(desc.Description),
                 desc.DedicatedVideoMemory / (1024 * 1024), HIWORD(version.HighPart), LOWORD(version.HighPart),
                 HIWORD(version.LowPart), LOWORD(version.LowPart), result);
}
} // namespace

Device::Device()
{
    if constexpr (UseDebugLayer)
    {
        EnableDebugLayer();
    }
    ThrowIfFailed(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)), "CreateDXGIFactory2");
    SelectAdapter();
    ThrowIfFailed(D3D12CreateDevice(adapter_.Get(), MinimumFeatureLevel, IID_PPV_ARGS(&device_)), "D3D12CreateDevice");
    if constexpr (UseDebugLayer)
    {
        debugCookie_ = StartDebugMessages(device_.Get());
    }
    ThrowIfFailed(device_->SetName(L"Main Device"), "ID3D12Device::SetName");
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

void Device::SelectAdapter()
{
    ComPtr<IDXGIAdapter1> candidate;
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
