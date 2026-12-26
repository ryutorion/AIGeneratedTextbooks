#pragma once

#include "CommandQueue.h"
#include "Device.h"
#include "FrameRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <span>
#include <string_view>
#include <vector>

// GPUの時間を、区間ごとに測る。結果は、フレームの枠が一周した後に届く。
class GpuTimer
{
public:
    struct Result
    {
        std::string_view name;
        double milliseconds = 0.0; // 最近のフレームをならした値
    };

    GpuTimer(const Device& device, const CommandQueue& queue);

    // この枠で前回測った結果を受け取り、測り始める。枠が空いてから呼ぶこと。
    void BeginFrame(UINT frameIndex);

    // このオブジェクトが生きている間に記録した命令を、1つの区間として測る。入れ子にしてよい。
    class Scope
    {
    public:
        Scope(GpuTimer& timer, ID3D12GraphicsCommandList* list, std::string_view name);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        GpuTimer& timer_;
        ID3D12GraphicsCommandList* list_;
        UINT query_;
    };

    // 測った値を、CPUから読めるバッファーへ写す命令を記録する。フレームの最後に呼ぶ。
    void EndFrame(ID3D12GraphicsCommandList* list) const;

    // 測った区間の一覧。nameは、Scopeに渡した文字列を指す。
    std::span<const Result> Results() const { return results_; }

private:
    static constexpr UINT MaxScopes = 32;
    static constexpr UINT QueriesPerFrame = MaxScopes * 2; // 始まりと終わり

    void AddResult(std::string_view name, double milliseconds);

    Microsoft::WRL::ComPtr<ID3D12QueryHeap> queries_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    const UINT64* ticks_ = nullptr;
    double millisecondsPerTick_ = 0.0;
    std::array<std::vector<std::string_view>, FrameRing::Count> scopes_; // 枠ごとの、測った区間の名前
    UINT frame_ = 0;
    std::vector<Result> results_;
};
