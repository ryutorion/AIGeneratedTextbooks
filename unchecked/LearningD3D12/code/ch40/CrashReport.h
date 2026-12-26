#pragma once

#include <windows.h>
#include <d3d12.h>

#ifdef _DEBUG
inline constexpr bool UseDred = true;
#else
inline constexpr bool UseDred = false;
#endif

// デバイスを作る前に呼ぶ。作った後の変更は、そのデバイスに効かない。
void EnableDred();

// デバイスを作った直後に呼ぶ。supportはD3D12_FEATURE_DUMP_FILEの結果。
void StartDumpFile(ID3D12Device* device, const D3D12_FEATURE_DATA_DUMP_FILE& support);

// デバイスが失われた後に呼ぶ。理由と、GPUがどこまで進んだかを記録し、ダンプの完成を待つ。
void ReportDeviceRemoved(ID3D12Device* device);
