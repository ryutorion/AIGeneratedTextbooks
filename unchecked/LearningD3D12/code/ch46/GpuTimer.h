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
        double latest = 0.0;       // いちばん新しい値。FrameRing::Count枚前のフレームのもの
        double start = 0.0;        // latestの、始まりの時刻。CPUの時計で、ミリ秒。別のキューの時刻とも比べられる
    };

    GpuTimer(const Device& device, const CommandQueue& queue);

    // この枠で前回測った結果を受け取り、測り始める。枠が空いてから呼ぶこと。
    void BeginFrame(UINT frameIndex);

    // 区間を1つ予約し、番号を返す。記録を始める前に、1つのスレッドから呼ぶ。
    UINT Reserve(std::string_view name);

    // 予約した区間の、始まりと終わりを記録する。別々のコマンドリストでもよく、どのスレッドから呼んでもよい。
    void Begin(ID3D12GraphicsCommandList* list, UINT scope) const { Stamp(list, scope, 0); }
    void End(ID3D12GraphicsCommandList* list, UINT scope) const { Stamp(list, scope, 1); }

    // 測った値を、CPUから読めるバッファーへ写す命令を記録する。フレームの最後に呼ぶ。
    void EndFrame(ID3D12GraphicsCommandList* list) const;

    // 測った区間の一覧。nameは、Reserveに渡した文字列を指す。
    std::span<const Result> Results() const { return results_; }

private:
    static constexpr UINT MaxScopes = 32;
    static constexpr UINT QueriesPerFrame = MaxScopes * 2; // 始まりと終わり

    void Stamp(ID3D12GraphicsCommandList* list, UINT scope, UINT end) const;
    void AddResult(std::string_view name, double milliseconds, double start);

    const Device& device_;
    const CommandQueue& queue_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> queries_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    const UINT64* ticks_ = nullptr;
    double millisecondsPerTick_ = 0.0;
    double cpuMillisecondsPerTick_ = 0.0;
    std::array<std::vector<std::string_view>, FrameRing::Count> scopes_; // 枠ごとの、測った区間の名前
    UINT frame_ = 0;
    std::vector<Result> results_;
};
