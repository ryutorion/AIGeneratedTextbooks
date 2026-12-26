#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 加速構造の置き場所の区切り（256バイト）に、切り上げる。
UINT64 AlignStructure(UINT64 size);

// 加速構造を置くバッファー。
Microsoft::WRL::ComPtr<ID3D12Resource> CreateStructureBuffer(const Device& device, UINT64 size, const wchar_t* name);

// 加速構造を作るときに使う、作業用のバッファー。
Microsoft::WRL::ComPtr<ID3D12Resource> CreateScratchBuffer(const Device& device, UINT64 size, const wchar_t* name);
