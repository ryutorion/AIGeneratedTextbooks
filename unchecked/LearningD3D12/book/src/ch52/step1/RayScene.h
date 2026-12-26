#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "Mesh.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <vector>

// レイを当てるための場面。
class RayScene
{
public:
    // 形ごとに、三角形を探すための木（BLAS）を作り、余ったメモリを詰める。終わるまで待つ。
    RayScene(const Device& device, CommandQueue& queue, CommandContext& commands, const GeometryPool& geometry);

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> meshes_;         // すべてのBLAS
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> meshAddresses_; // 形の番号の順
};
