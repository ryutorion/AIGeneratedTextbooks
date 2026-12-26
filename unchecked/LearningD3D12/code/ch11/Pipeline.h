#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>

// 書き込み用のバッファーを1つだけ、u0で受け取るルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateOutputRootSignature(const Device& device, const wchar_t* name);

// コンピュートシェーダーのPSOを作る。ドライバーの変換はここで起きる。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device,
                                                                  ID3D12RootSignature* rootSignature,
                                                                  std::span<const std::byte> shader,
                                                                  const wchar_t* name);
