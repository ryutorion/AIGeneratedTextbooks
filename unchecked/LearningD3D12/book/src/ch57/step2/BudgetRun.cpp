#include "BudgetRun.h"

#include "Log.h"

#include <algorithm>
#include <vector>

Camera BudgetRun::View() const
{
    const Place& place = Places[std::min(frame_ / (WarmUpFrames + MeasuredFrames), Places.size() - 1)];
    return {place.position, place.yaw, place.pitch};
}

bool BudgetRun::Add(std::span<const GpuTimer::Result> gpuTimes, double cpu, double vram)
{
    const std::size_t place = frame_ / (WarmUpFrames + MeasuredFrames);
    if (place >= Places.size())
    {
        return true;
    }
    if (frame_ % (WarmUpFrames + MeasuredFrames) >= WarmUpFrames)
    {
        BudgetMeter& meter = meters_[place];
        for (const GpuTimer::Result& time : gpuTimes)
        {
            meter.Add(time.name, time.latest);
        }
        meter.Add("CPU", cpu);
        meter.Add("VRAM", vram);
    }
    ++frame_;
    return frame_ == Places.size() * (WarmUpFrames + MeasuredFrames);
}

bool BudgetRun::Report() const
{
    bool isMet = true;
    for (std::size_t i = 0; i < Places.size(); ++i)
    {
        const std::vector<BudgetLine> lines = meters_[i].Compare(budget_);
        isMet = isMet && AllMet(lines);
        Log("予算          : {}", Places[i].name);
        for (const BudgetLine& line : lines)
        {
            Log("  {} {:8.3f} / {:8.3f}  {}", line.IsMet() ? "○" : "×", line.measured, line.limit, line.name);
        }
    }
    Log("予算の結果    : {}", isMet ? "すべて収まった" : "超えた物がある");
    return isMet;
}
