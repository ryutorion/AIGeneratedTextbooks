#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// シェーダーから見えるディスクリプタ（SRV、UAV、CBV）を並べる、ただ1つの配列。
class DescriptorHeap
{
public:
    static constexpr UINT Capacity = 4096;

    explicit DescriptorHeap(const Device& device);

    // 空いている番号を、続けてcount個取り、先頭を返す。返却の仕組みは、第24章で作る。
    UINT Allocate(UINT count = 1);

    D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT index) const; // 書き込むときの番地
    D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT index) const; // 描画で指定するときの番地
    ID3D12DescriptorHeap* Get() const { return heap_.Get(); }

private:
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    UINT descriptorSize_ = 0;
    UINT used_ = 0;
};
