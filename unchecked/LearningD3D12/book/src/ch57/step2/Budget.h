#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

// 設計書で決めた、上限の一覧。時間の単位はミリ秒。
struct Budget
{
    struct Pass
    {
        std::string name; // GpuTimerの区間の名前
        double limit = 0.0;
    };

    double frame = 0.0; // GPUの1フレーム
    double cpu = 0.0;   // メインスレッドの1フレーム。待つ時間は含まない
    double vram = 0.0;  // MB
    std::vector<Pass> passes;

    // JSONの文字列から読む。passesの合計がframeを超えていたら、例外を投げる。
    static Budget Parse(std::string_view text);
};

// 予算と、測った値の比較。
struct BudgetLine
{
    std::string name;
    double limit = 0.0; // 0なら、予算が決まっていない
    double measured = 0.0;

    bool IsMet() const { return measured <= limit; }
};

// 1フレームずつ値を集め、予算と比べる。
class BudgetMeter
{
public:
    void Add(std::string_view name, double value);

    // 100枚に95枚が収まる値を、予算と比べる。予算の順に並べ、予算にない物は最後に並べる。
    std::vector<BudgetLine> Compare(const Budget& budget) const;

private:
    struct Series
    {
        std::string name;
        std::vector<double> values;
    };
    std::vector<Series> series_;
};

// 1つでも超えていたら、false。
bool AllMet(std::span<const BudgetLine> lines);
