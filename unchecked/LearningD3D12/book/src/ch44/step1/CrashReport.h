#pragma once

#include <windows.h>
#include <d3d12.h>

// デバイスを作る前に呼ぶ。作った後の変更は、そのデバイスに効かない。
void EnableDred();

// デバイスが失われた後に呼ぶ。理由と、GPUがどこまで進んだかを記録し、ダンプの完成を待つ。
void ReportDeviceRemoved(ID3D12Device* device);
