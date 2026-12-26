#pragma once

#include "Budget.h"
#include "Camera.h"
#include "GpuTimer.h"

#include <array>
#include <cstddef>
#include <span>
#include <utility>

// 決まった場所を順に回り、予算を守れているかを調べる。
class BudgetRun
{
public:
    explicit BudgetRun(Budget budget) : budget_(std::move(budget)) {}

    // このフレームで使うカメラ。
    Camera View() const;

    // 1フレームの終わりに呼ぶ。cpuはミリ秒、vramはMB。すべての場所を回り終えたら、trueを返す。
    bool Add(std::span<const GpuTimer::Result> gpuTimes, double cpu, double vram);

    // 場所ごとの結果をログに書く。1つでも超えていたら、falseを返す。
    bool Report() const;

private:
    static constexpr std::size_t WarmUpFrames = 120;   // 絵の読み込みと、GPUの結果の遅れを待つ
    static constexpr std::size_t MeasuredFrames = 600; // 95パーセントの値の上に、30枚が残る

    struct Place
    {
        const char* name;
        Float3 position;
        float yaw;
        float pitch;
    };
    // 重い処理が、場所ごとに違うように選ぶ。
    static constexpr std::array<Place, 4> Places{{
        {"始まりの場所", {0.0f, 2.0f, -4.0f}, 0.0f, 0.4f},
        {"茂みの前", {0.0f, 1.2f, 1.5f}, 0.0f, 0.0f},
        {"壺の後ろ", {1.0f, 0.8f, 3.5f}, 0.0f, 0.0f},
        {"高い所", {0.0f, 3.0f, -3.0f}, 0.0f, 0.3f},
    }};

    Budget budget_;
    std::array<BudgetMeter, Places.size()> meters_;
    std::size_t frame_ = 0; // すべての場所を通した番号
};
