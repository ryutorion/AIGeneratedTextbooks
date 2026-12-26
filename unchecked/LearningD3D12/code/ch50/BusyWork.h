#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// GPUを忙しくするための、意味のない計算。
class BusyWork
{
public:
    explicit BusyWork(const Device& device);

    // groupCountに比例した時間がかかる計算を、記録する。1回の命令を、短い時間で終わらせること。
    void Record(ID3D12GraphicsCommandList* list, UINT groupCount) const;

private:
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> result_;
};
