#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "GpuMemory.h"
#include "Image.h"
#include "Mesh.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>

// 茂みのBLAS。不透明度の地図の細かさを変えた物を、並べて持つ。
class BushShape
{
public:
    static constexpr UINT NoMap = 0; // 地図を使わない。いつもシェーダーに聞く
    static constexpr std::array<UINT, 4> Levels{2, 4, 6, 8}; // 三角形を、4のLevels乗個に分ける
    static constexpr UINT Count = static_cast<UINT>(Levels.size()) + 1;
    static constexpr UINT Finest = Count - 1;

    // meshは、GeometryPoolの中での茂みの番号。作り終わるまで待つ。
    BushShape(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
              const GeometryPool& geometry, UINT mesh, const Image& leaf);

    // detailは、0ならNoMap、1からは、Levels[detail - 1]の細かさ。
    D3D12_GPU_VIRTUAL_ADDRESS Address(UINT detail) const { return structures_[detail]->GetGPUVirtualAddress(); }

private:
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, Levels.size()> maps_; // レイを飛ばす間も、GPUが読む
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, Count> structures_;
};
