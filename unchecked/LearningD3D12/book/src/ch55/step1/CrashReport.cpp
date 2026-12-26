#include "CrashReport.h"

#include "Aftermath.h"
#include "Breadcrumbs.h"
#include "DumpFile.h"
#include "Error.h"
#include "Log.h"
#include "Text.h"

#include <format>
#include <string>

#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
bool dredEnabled = false;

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
        const BreadcrumbTrail trail{
            .count = node->BreadcrumbCount,
            .completed = completed,
            .history = node->pCommandHistory,
            .contexts = {node->pBreadcrumbContexts, node->BreadcrumbContextsCount},
        };
        const std::string path = FindMarkerPath(trail);
        Log("  未完了      : {} / {} 完了 {}/{} 場所 {}",
            NameOf(node->pCommandQueueDebugNameW, node->pCommandQueueDebugNameA),
            NameOf(node->pCommandListDebugNameW, node->pCommandListDebugNameA), completed, node->BreadcrumbCount,
            path.empty() ? "(目印なし)" : path);
        for (const std::string& line : DescribeBreadcrumbs(trail, 3))
        {
            Log("    {}", line);
        }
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

} // namespace

void EnableDred()
{
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> settings;
    ThrowIfFailed(D3D12GetDebugInterface(IID_PPV_ARGS(&settings)), "D3D12GetDebugInterface(DRED)");
    settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON); // 目印の文字も残す
    dredEnabled = true;
}

void ReportDeviceRemoved(ID3D12Device* device)
{
    const HRESULT reason = device->GetDeviceRemovedReason();
    Log("デバイス削除  : {} ({})", ReasonName(reason), HexText(reason));

    if (dredEnabled)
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
    WaitForAftermath();
}
