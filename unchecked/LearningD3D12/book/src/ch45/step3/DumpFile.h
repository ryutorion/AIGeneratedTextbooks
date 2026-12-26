#pragma once

#include "DumpOptions.h"

#include <windows.h>
#include <d3d12.h>

// GPUが止まったときの、.dxdmpの作成を準備する。デバイスを作った直後に呼ぶ。
// supportは、D3D12_FEATURE_DUMP_FILEの結果。
void StartDumpFile(ID3D12Device* device, const D3D12_FEATURE_DATA_DUMP_FILE& support, const DumpOptions& options);

// デバイスが失われた後に呼ぶ。ダンプが作られていれば、完成まで待つ。
void WaitForDump();
