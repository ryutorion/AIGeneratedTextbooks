#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "Mesh.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 茂みのBLAS。穴があるので、ほかの形とは別に作る。
class BushShape
{
public:
    // meshは、GeometryPoolの中での茂みの番号。作り終わるまで待つ。
    BushShape(const Device& device, CommandQueue& queue, CommandContext& commands, const GeometryPool& geometry,
              UINT mesh);

    D3D12_GPU_VIRTUAL_ADDRESS Address() const { return structure_->GetGPUVirtualAddress(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> structure_;
};
