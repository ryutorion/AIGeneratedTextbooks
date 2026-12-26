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

// デバイスが失われた後に呼ぶ。理由と、GPUがどこまで進んだかを記録する。
void ReportDeviceRemoved(ID3D12Device* device);
