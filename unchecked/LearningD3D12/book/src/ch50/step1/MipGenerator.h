#pragma once

#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// テクスチャの0段目から、残りの段をコンピュートシェーダーで作る。
class MipGenerator
{
public:
    explicit MipGenerator(const Device& device);

    // R8G8B8A8_TYPELESSで作った、UAVを使えるテクスチャに使う。
    // 呼ぶ前は全段がCopyDestination、呼んだ後は全段がPixelShaderReadになる。
    // 戻り値は、段を作るときだけ使うディスクリプタ。GPUが終えるまで持っておくこと。
    [[nodiscard]] DescriptorRange Generate(ID3D12GraphicsCommandList10* list, DescriptorHeap& descriptors,
                                           ID3D12Resource* texture) const;

private:
    const Device& device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
};
