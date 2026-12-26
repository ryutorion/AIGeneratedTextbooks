#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>

// 指定した種類のヒープに、sizeバイトのバッファーを作る。シェーダーから書くなら、flagsで許可する。
Microsoft::WRL::ComPtr<ID3D12Resource> CreateBuffer(const Device& device, D3D12_HEAP_TYPE heapType, UINT64 size,
                                                    const wchar_t* name,
                                                    D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE);

// 中身が変わらないバッファーを、GPUから最も速く読めるVRAMに作る。転送が終わるまで待つ。
Microsoft::WRL::ComPtr<ID3D12Resource> CreateStaticBuffer(const Device& device, CommandQueue& queue,
                                                          CommandContext& commands, std::span<const std::byte> data,
                                                          const wchar_t* name);
