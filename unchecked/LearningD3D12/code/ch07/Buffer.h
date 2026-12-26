#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 指定した種類のヒープに、sizeバイトのバッファーを作る。
Microsoft::WRL::ComPtr<ID3D12Resource> CreateBuffer(const Device& device, D3D12_HEAP_TYPE heapType, UINT64 size,
                                                    const wchar_t* name);
