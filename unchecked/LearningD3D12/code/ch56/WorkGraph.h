#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <span>

// 始まりのノードが1つだけの、ワークグラフ。
class WorkGraph
{
public:
    // 同時に使える作業場所の数。1フレームの中で、別のコマンドリストに記録しても混ざらない。
    static constexpr UINT SlotCount = 2;

    // libraryの中の、すべてのノードをつなぐ。
    WorkGraph(const Device& device, ID3D12RootSignature* rootSignature, std::span<const std::byte> library,
              const wchar_t* name);

    // recordを、始まりのノードへ1つ渡す。ルート引数を設定した後で呼ぶ。
    // 同じslotは、いつも同じ順にGPUで動くこと。
    void Run(ID3D12GraphicsCommandList10* list, UINT slot, std::span<const std::byte> record);

private:
    Microsoft::WRL::ComPtr<ID3D12StateObject> pipeline_;
    D3D12_PROGRAM_IDENTIFIER program_{};
    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> memory; // GPUが、レコードなどを置く
        bool isReady = false; // 1回目の準備が済んだか
    };
    std::array<Slot, SlotCount> slots_;
};
