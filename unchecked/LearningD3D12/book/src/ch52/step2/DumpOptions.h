#pragma once

#include <windows.h>
#include <d3d12.h>

#include <span>
#include <string>
#include <string_view>

// ダンプのために、ドライバーに何を集めさせるか。
struct DumpOptions
{
    D3D12_DUMP_FILE_DRIVER_OPTIONS driver = D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD;
    bool markers = false; // PIXの目印とオブジェクトの名前を、ドライバーにも伝える
};

// 起動の引数から決める。例: "dump=medium"、"dump=resources"、"dump=markers"。組み合わせてよい。
DumpOptions ParseDumpOptions(std::span<const std::string_view> arguments);

// 対応していない設定を外す。maskは、D3D12_FEATURE_DATA_DUMP_FILEの物。
D3D12_DUMP_FILE_DRIVER_OPTIONS SupportedOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options, UINT mask);

// ログに書くための名前。
std::string DescribeOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options);
