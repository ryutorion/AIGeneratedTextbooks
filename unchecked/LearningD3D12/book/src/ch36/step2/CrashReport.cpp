#include "CrashReport.h"

#include "Error.h"
#include "Log.h"
#include "Text.h"

#include <atomic>
#include <chrono>
#include <format>
#include <semaphore>
#include <string>

#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
// コールバックは引数でデバイスを受け取れない。参照を増減させてもいけないので、所有しないポインターを置く。
ID3D12DeviceDumpFile* dumpDevice = nullptr;
std::atomic<bool> dumpStarted = false;
std::binary_semaphore dumpFinished{0};

std::string HexText(HRESULT hr)
{
    return std::format("0x{:08X}", static_cast<unsigned>(hr));
}

const char* ReasonName(HRESULT reason)
{
    switch (reason)
    {
    case DXGI_ERROR_DEVICE_HUNG:
        return "DEVICE_HUNG";
    case DXGI_ERROR_DEVICE_REMOVED:
        return "DEVICE_REMOVED";
    case DXGI_ERROR_DEVICE_RESET:
        return "DEVICE_RESET";
    case DXGI_ERROR_DRIVER_INTERNAL_ERROR:
        return "DRIVER_INTERNAL_ERROR";
    case DXGI_ERROR_INVALID_CALL:
        return "INVALID_CALL";
    default:
        return "その他";
    }
}

const char* StateName(D3D12_DRED_DEVICE_STATE state)
{
    switch (state)
    {
    case D3D12_DRED_DEVICE_STATE_HUNG:
        return "ハング";
    case D3D12_DRED_DEVICE_STATE_FAULT:
        return "フォルト";
    case D3D12_DRED_DEVICE_STATE_PAGEFAULT:
        return "ページフォルト";
    default:
        return "不明";
    }
}

// 本書で使う操作だけに名前を付ける。ほかは番号で表示し、d3d12.hのD3D12_AUTO_BREADCRUMB_OPで調べる。
std::string OperationName(D3D12_AUTO_BREADCRUMB_OP operation)
{
    switch (operation)
    {
    case D3D12_AUTO_BREADCRUMB_OP_SETMARKER:
        return "SetMarker";
    case D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT:
        return "BeginEvent";
    case D3D12_AUTO_BREADCRUMB_OP_ENDEVENT:
        return "EndEvent";
    case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED:
        return "DrawInstanced";
    case D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED:
        return "DrawIndexedInstanced";
    case D3D12_AUTO_BREADCRUMB_OP_EXECUTEINDIRECT:
        return "ExecuteIndirect";
    case D3D12_AUTO_BREADCRUMB_OP_DISPATCH:
        return "Dispatch";
    case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION:
        return "CopyBufferRegion";
    case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION:
        return "CopyTextureRegion";
    case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE:
        return "CopyResource";
    case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW:
        return "ClearRenderTargetView";
    case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW:
        return "ClearDepthStencilView";
    case D3D12_AUTO_BREADCRUMB_OP_PRESENT:
        return "Present";
    case D3D12_AUTO_BREADCRUMB_OP_RESOLVEQUERYDATA:
        return "ResolveQueryData";
    case D3D12_AUTO_BREADCRUMB_OP_BUILDRAYTRACINGACCELERATIONSTRUCTURE:
        return "BuildRaytracingAccelerationStructure";
    case D3D12_AUTO_BREADCRUMB_OP_DISPATCHRAYS:
        return "DispatchRays";
    case D3D12_AUTO_BREADCRUMB_OP_DISPATCHMESH:
        return "DispatchMesh";
    case D3D12_AUTO_BREADCRUMB_OP_BARRIER:
        return "Barrier";
    case D3D12_AUTO_BREADCRUMB_OP_BEGIN_COMMAND_LIST:
        return "BeginCommandList";
    case D3D12_AUTO_BREADCRUMB_OP_DISPATCHGRAPH:
        return "DispatchGraph";
    default:
        return std::format("操作{}", static_cast<int>(operation));
    }
}

std::string NameOf(const wchar_t* wide, const char* narrow)
{
    if (wide)
    {
        return ToUtf8(wide);
    }
    return narrow ? narrow : "(名前なし)";
}

void LogBreadcrumbs(ID3D12DeviceRemovedExtendedData2* dred)
{
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 output{};
    if (const HRESULT hr = dred->GetAutoBreadcrumbsOutput1(&output); FAILED(hr))
    {
        Log("パンくず      : 取得できません ({})", HexText(hr));
        return;
    }

    constexpr UINT historySize = 65536; // 古い記録は上書きされる
    unsigned finished = 0;
    unsigned unfinished = 0;
    for (const D3D12_AUTO_BREADCRUMB_NODE1* node = output.pHeadAutoBreadcrumbNode; node; node = node->pNext)
    {
        const UINT completed = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;
        if (completed >= node->BreadcrumbCount)
        {
            ++finished;
            continue;
        }
        ++unfinished;
        Log("  未完了      : {} / {} 完了 {}/{} 次の操作 {}",
            NameOf(node->pCommandQueueDebugNameW, node->pCommandQueueDebugNameA),
            NameOf(node->pCommandListDebugNameW, node->pCommandListDebugNameA), completed, node->BreadcrumbCount,
            node->pCommandHistory ? OperationName(node->pCommandHistory[completed % historySize]) : "(記録なし)");
    }
    Log("パンくず      : 未完了 {}個、完了 {}個", unfinished, finished);
}

void LogAllocations(const char* label, const D3D12_DRED_ALLOCATION_NODE1* node)
{
    for (; node; node = node->pNext)
    {
        Log("  {}: {} (種類 {})", label, NameOf(node->ObjectNameW, node->ObjectNameA),
            static_cast<int>(node->AllocationType));
    }
}

void LogPageFault(ID3D12DeviceRemovedExtendedData2* dred)
{
    D3D12_DRED_PAGE_FAULT_OUTPUT2 output{};
    if (const HRESULT hr = dred->GetPageFaultAllocationOutput2(&output); FAILED(hr))
    {
        Log("ページフォルト: 取得できません ({})", HexText(hr));
        return;
    }
    if (output.PageFaultVA == 0)
    {
        Log("ページフォルト: なし");
        return;
    }
    Log("ページフォルト: アドレス 0x{:X}", output.PageFaultVA);
    LogAllocations("存在する    ", output.pHeadExistingAllocationNode);
    LogAllocations("解放済み    ", output.pHeadRecentFreedAllocationNode);
}

// 次の2つは、ランタイムがダンプを作るときに呼ぶ。
UINT OnDumpBegin(UINT64)
{
    dumpStarted = true;
    WriteLog("ダンプ        : 作成を開始");
    return 1; // 1なら作る。0ならやめる
}

void OnDumpEnd(const wchar_t* path)
{
    Log("ダンプ        : {}", path ? ToUtf8(path) : "(パスなし)");
    dumpFinished.release();
}

const char* ErrorCodeName(D3D12_DEVICE_ERROR_CODE code)
{
    switch (code)
    {
    case D3D12_DEVICE_ERROR_NONE:
        return "なし";
    case D3D12_DEVICE_ERROR_DEVICE_HUNG:
        return "ハング";
    case D3D12_DEVICE_ERROR_PAGE_FAULT:
        return "ページフォルト";
    default:
        return "不明";
    }
}

void WaitForDump()
{
    using namespace std::chrono_literals;

    if (!dumpDevice)
    {
        return;
    }
    // プロセスが先に終わると、ダンプは完成しない。
    bool finished = dumpFinished.try_acquire_for(2s);
    if (!finished && (dumpStarted || dumpDevice->GetDeviceErrorCode() != D3D12_DEVICE_ERROR_NONE))
    {
        finished = dumpFinished.try_acquire_for(30s);
    }
    const D3D12_DEVICE_ERROR_CODE code = dumpDevice->GetDeviceErrorCode();
    Log("エラーコード  : {} ({})", ErrorCodeName(code), static_cast<unsigned>(code));
    if (!finished)
    {
        Log("ダンプ        : {}", dumpStarted ? "時間内に完成しませんでした" : "作られませんでした");
    }
}
} // namespace

void EnableDred()
{
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> settings;
    ThrowIfFailed(D3D12GetDebugInterface(IID_PPV_ARGS(&settings)), "D3D12GetDebugInterface(DRED)");
    settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
}

void StartDumpFile(ID3D12Device* device, const D3D12_FEATURE_DATA_DUMP_FILE& support)
{
    if (!support.SupportedByOS)
    {
        Log("ダンプ        : 使えません。Windowsの更新が必要です");
        return;
    }
    ComPtr<ID3D12DeviceDumpFile> dump;
    ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&dump)), "QueryInterface(ID3D12DeviceDumpFile)");
    if (support.DumpFileDriverOptionsMask & D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD)
    {
        ThrowIfFailed(dump->ConfigureDumpFile(D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD), "ConfigureDumpFile");
    }
    dump->RetainDumpFile(TRUE); // 既定では、終了のコールバックから戻ると消される
    dumpDevice = dump.Get();
    dump->SetDumpFileCallbacks(OnDumpBegin, OnDumpEnd);
}

void ReportDeviceRemoved(ID3D12Device* device)
{
    const HRESULT reason = device->GetDeviceRemovedReason();
    Log("デバイス削除  : {} ({})", ReasonName(reason), HexText(reason));

    if constexpr (UseDred)
    {
        ComPtr<ID3D12DeviceRemovedExtendedData2> dred;
        if (const HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&dred)); FAILED(hr))
        {
            Log("DRED          : 取得できません ({})", HexText(hr));
        }
        else
        {
            Log("DREDの判定    : {}", StateName(dred->GetDeviceState()));
            LogBreadcrumbs(dred.Get());
            LogPageFault(dred.Get());
        }
    }
    WaitForDump();
}
