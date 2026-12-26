#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>

class PipelineLibrary;

// 中身を指定して、ルートシグネチャを作る。
Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateRootSignature(const Device& device,
                                                                const D3D12_ROOT_SIGNATURE_DESC1& contents,
                                                                const wchar_t* name);

// コンピュートシェーダーのPSOを作る。ドライバーの変換はここで起きる。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateComputePipeline(const Device& device,
                                                                  ID3D12RootSignature* rootSignature,
                                                                  std::span<const std::byte> shader,
                                                                  const wchar_t* name,
                                                                  D3D12_PIPELINE_STATE_FLAGS flags = D3D12_PIPELINE_STATE_FLAG_NONE);

// 描画のPSOのうち、描くものによって変わる部分。
struct GraphicsPipelineDesc
{
    ID3D12RootSignature* rootSignature;
    std::span<const std::byte> vertexShader; // meshShaderを使うなら、空
    std::span<const std::byte> amplificationShader; // meshShaderの前に動かす物。なくてもよい
    std::span<const std::byte> meshShader;
    std::span<const std::byte> pixelShader; // 空なら、深度だけを描く
    std::span<const D3D12_INPUT_ELEMENT_DESC> inputLayout;
    DXGI_FORMAT renderTargetFormat = DXGI_FORMAT_UNKNOWN; // UNKNOWNなら、色を描かない
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN; // UNKNOWNなら、深度を使わない
    D3D12_COMPARISON_FUNC depthComparison = D3D12_COMPARISON_FUNC_GREATER; // Reversed-Zでは、大きいほど手前
    bool blend = false; // trueなら、ピクセルシェーダーのアルファの割合で、元の色に混ぜる
    float slopeScaledDepthBias = 0.0f;             // 傾いた面ほど、奥行きを大きくずらす。負なら奥へ（Reversed-Z）
};

// 三角形を描くPSOを作る。libraryを渡すと、残してある物があれば使う。meshShaderのPSOには、libraryを使えない。
Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(const Device& device,
                                                                   const GraphicsPipelineDesc& contents,
                                                                   const wchar_t* name,
                                                                   PipelineLibrary* library = nullptr);
