#pragma once

#include "Device.h"
#include "ResidencyPlan.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// 登録したヒープを、上限に合わせてVRAMに置いたり、追い出したりする。
class ResidencyManager
{
public:
    explicit ResidencyManager(const Device& device);

    // 作ったばかりの、常駐しているヒープを登録する。戻り値は、0から順に増える番号。
    std::size_t Add(ID3D12Heap* heap);

    // 毎フレーム、GPUの枠が空いた後に1回呼ぶ。wantedは、使いたい番号を大事な順に並べたもの。
    // limitは、登録した物すべてで使ってよいバイト数。OSの予算のほうが小さければ、そちらに合わせる。
    void Update(std::span<const std::size_t> wanted, UINT64 limit);

    // 今のフレームで使えるならtrue。trueを返した物は、使ったものとして覚える。
    bool Use(std::size_t index);

    UINT64 ResidentBytes() const;

private:
    const Device& device_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_; // 読み込みの完了を知る
    UINT64 lastLoad_ = 0;
    std::uint64_t frame_ = 0;
    std::vector<ID3D12Heap*> heaps_;
    std::vector<ResidencyState> states_; // heaps_と同じ順
    std::vector<UINT64> loads_;          // 同じ。fence_がこの値になれば、読み込みが終わっている
};
