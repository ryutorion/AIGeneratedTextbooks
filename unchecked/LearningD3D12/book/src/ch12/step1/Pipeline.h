#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>

// 書き込み用のバッファーを1つだけ、u0で受け取るルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateOutputRootSignature(const Device& device, const wchar_t* name);

// 何も受け取らないルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateEmptyRootSignature(const Device& device, const wchar_t* name);

// コンピュートシェーダーのPSOを作る。ドライバーの変換はここで起きる。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device,
                                                                  ID3D12RootSignature* rootSignature,
                                                                  std::span<const std::byte> shader,
                                                                  const wchar_t* name);

// 三角形を描くPSOを作る。奥行きは調べず、色を混ぜずに上書きする。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device,
                                                                   ID3D12RootSignature* rootSignature,
                                                                   std::span<const std::byte> vertexShader,
                                                                   std::span<const std::byte> pixelShader,
                                                                   DXGI_FORMAT renderTargetFormat, const wchar_t* name);
