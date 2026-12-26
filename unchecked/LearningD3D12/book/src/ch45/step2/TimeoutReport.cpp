#include "TimeoutReport.h"

#include "Error.h"
#include "Log.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <optional>

using Microsoft::WRL::ComPtr;

namespace
{
const char* GraphicsName(DXGI_GRAPHICS_PREEMPTION_GRANULARITY granularity)
{
    switch (granularity)
    {
    case DXGI_GRAPHICS_PREEMPTION_DMA_BUFFER_BOUNDARY:
        return "送った命令のまとまりの間";
    case DXGI_GRAPHICS_PREEMPTION_PRIMITIVE_BOUNDARY:
        return "三角形の間";
    case DXGI_GRAPHICS_PREEMPTION_TRIANGLE_BOUNDARY:
        return "三角形の途中";
    case DXGI_GRAPHICS_PREEMPTION_PIXEL_BOUNDARY:
        return "画素の間";
    case DXGI_GRAPHICS_PREEMPTION_INSTRUCTION_BOUNDARY:
        return "シェーダーの命令の間";
    default:
        return "不明";
    }
}

const char* ComputeName(DXGI_COMPUTE_PREEMPTION_GRANULARITY granularity)
{
    switch (granularity)
    {
    case DXGI_COMPUTE_PREEMPTION_DMA_BUFFER_BOUNDARY:
        return "送った命令のまとまりの間";
    case DXGI_COMPUTE_PREEMPTION_DISPATCH_BOUNDARY:
        return "Dispatchの間";
    case DXGI_COMPUTE_PREEMPTION_THREAD_GROUP_BOUNDARY:
        return "スレッドグループの間";
    case DXGI_COMPUTE_PREEMPTION_THREAD_BOUNDARY:
        return "スレッドの間";
    case DXGI_COMPUTE_PREEMPTION_INSTRUCTION_BOUNDARY:
        return "シェーダーの命令の間";
    default:
        return "不明";
    }
}

// 値がなければ空。ない場合は、Windowsの既定値が使われる。
std::optional<DWORD> ReadSetting(const wchar_t* name)
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers", name,
                                        RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? std::optional(value) : std::nullopt;
}
} // namespace

void ReportTimeout(const Device& device)
{
    ComPtr<IDXGIAdapter4> adapter;
    ThrowIfFailed(device.Factory()->EnumAdapterByLuid(device.Get()->GetAdapterLuid(), IID_PPV_ARGS(&adapter)),
                  "EnumAdapterByLuid");
    DXGI_ADAPTER_DESC3 desc{};
    ThrowIfFailed(adapter->GetDesc3(&desc), "IDXGIAdapter4::GetDesc3");
    Log("中断、描画    : {}", GraphicsName(desc.GraphicsPreemptionGranularity));
    Log("中断、計算    : {}", ComputeName(desc.ComputePreemptionGranularity));

    const std::optional<DWORD> level = ReadSetting(L"TdrLevel");
    const std::optional<DWORD> delay = ReadSetting(L"TdrDelay");
    if (level || delay)
    {
        Log("TDRの設定     : 変更あり (TdrLevel {}、TdrDelay {}秒)", level.value_or(3), delay.value_or(2));
    }
    else
    {
        Log("TDRの設定     : 既定値 (2秒)");
    }
}
