#include "Breadcrumbs.h"

#include "Text.h"

#include <algorithm>
#include <format>
#include <string_view>

namespace
{
constexpr UINT HistorySize = 65536; // 古い記録は上書きされる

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

// indexの操作に付いた文字。なければ空。
std::string ContextOf(const BreadcrumbTrail& trail, UINT index)
{
    const auto found = std::ranges::lower_bound(trail.contexts, index, {}, &D3D12_DRED_BREADCRUMB_CONTEXT::BreadcrumbIndex);
    if (found == trail.contexts.end() || found->BreadcrumbIndex != index || !found->pContextString)
    {
        return {};
    }
    return ToUtf8(found->pContextString);
}

// まだ残っている、最も古い操作の番号。
UINT FirstIndex(const BreadcrumbTrail& trail)
{
    return trail.count > HistorySize ? trail.count - HistorySize : 0;
}
} // namespace

std::string FindMarkerPath(const BreadcrumbTrail& trail)
{
    if (!trail.history)
    {
        return {};
    }
    std::vector<std::string> open; // まだ閉じていない目印
    for (UINT i = FirstIndex(trail); i < std::min(trail.completed, trail.count); ++i)
    {
        const D3D12_AUTO_BREADCRUMB_OP operation = trail.history[i % HistorySize];
        if (operation == D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT)
        {
            const std::string text = ContextOf(trail, i);
            open.push_back(text.empty() ? "(名前なし)" : text);
        }
        else if (operation == D3D12_AUTO_BREADCRUMB_OP_ENDEVENT && !open.empty())
        {
            open.pop_back();
        }
    }

    std::string path;
    for (const std::string& name : open)
    {
        path += (path.empty() ? "" : " > ") + name;
    }
    return path;
}

std::vector<std::string> DescribeBreadcrumbs(const BreadcrumbTrail& trail, UINT around)
{
    std::vector<std::string> lines;
    if (!trail.history)
    {
        return lines;
    }
    const UINT begin = std::max(FirstIndex(trail), trail.completed > around ? trail.completed - around : 0);
    const UINT end = std::min(trail.count, trail.completed + around + 1);
    for (UINT i = begin; i < end; ++i)
    {
        const std::string_view mark = i < trail.completed ? "済" : i == trail.completed ? "→" : "  ";
        const std::string text = ContextOf(trail, i);
        lines.push_back(std::format("{} {} {}{}", mark, i, OperationName(trail.history[i % HistorySize]),
                                    text.empty() ? "" : " 「" + text + "」"));
    }
    return lines;
}
