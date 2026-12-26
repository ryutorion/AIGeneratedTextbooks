#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>

// 書き込み用のバッファーを1つだけ、u0で受け取るルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateOutputRootSignature(const Device& device, const wchar_t* name);

// 中身を指定して、ルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateRootSignature(const Device& device,
                                                                const D3D12_ROOT_SIGNATURE_DESC1& contents,
                                                                const wchar_t* name);

// コンピュートシェーダーのPSOを作る。ドライバーの変換はここで起きる。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device,
                                                                  ID3D12RootSignature* rootSignature,
                                                                  std::span<const std::byte> shader,
                                                                  const wchar_t* name);

// 描画のPSOのうち、描くものによって変わる部分。
struct GraphicsPipelineDesc
{
    ID3D12RootSignature* rootSignature;
    std::span<const std::byte> vertexShader;
    std::span<const std::byte> pixelShader;
    std::span<const D3D12_INPUT_ELEMENT_DESC> inputLayout;
    DXGI_FORMAT renderTargetFormat;
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN; // UNKNOWNなら、深度を使わない
};

// 三角形を描くPSOを作る。奥行きは調べず、色を混ぜずに上書きする。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device,
                                                                   const GraphicsPipelineDesc& contents,
                                                                   const wchar_t* name);
