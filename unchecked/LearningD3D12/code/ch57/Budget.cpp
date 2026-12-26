#include "Budget.h"

#include "Json.h"
#include "Statistics.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace
{
double ReadLimit(const Json& json, std::string_view name)
{
    const double limit = json[name].Number();
    if (limit <= 0.0)
    {
        throw std::runtime_error(std::format("予算の{}は、0より大きくしてください", name));
    }
    return limit;
}

constexpr std::string_view FrameName = "フレーム";
constexpr std::string_view CpuName = "CPU";
constexpr std::string_view VramName = "VRAM";
} // namespace

Budget Budget::Parse(std::string_view text)
{
    const Json json = Json::Parse(text);
    Budget budget{.frame = ReadLimit(json, "frame"), .cpu = ReadLimit(json, "cpu"), .vram = ReadLimit(json, "vram")};
    double total = 0.0;
    for (const auto& [name, limit] : json["passes"].Members())
    {
        budget.passes.push_back({name, limit.Number()});
        total += limit.Number();
    }
    if (total > budget.frame + 1.0e-6) // 小数の足し算の誤差は許す
    {
        throw std::runtime_error(std::format("パスの予算の合計{:.2f}が、フレームの予算{:.2f}を超えています", total, budget.frame));
    }
    return budget;
}

void BudgetMeter::Add(std::string_view name, double value)
{
    auto found = std::ranges::find(series_, name, &Series::name);
    if (found == series_.end())
    {
        series_.push_back({std::string(name), {}});
        found = series_.end() - 1;
    }
    found->values.push_back(value);
}

std::vector<BudgetLine> BudgetMeter::Compare(const Budget& budget) const
{
    std::vector<BudgetLine> lines{
        {std::string(FrameName), budget.frame}, {std::string(CpuName), budget.cpu}, {std::string(VramName), budget.vram}};
    for (const Budget::Pass& pass : budget.passes)
    {
        lines.push_back({pass.name, pass.limit});
    }
    for (const Series& series : series_)
    {
        const double measured = Percentile(series.values, 95.0);
        const auto line = std::ranges::find(lines, series.name, &BudgetLine::name);
        if (line == lines.end())
        {
            lines.push_back({series.name, 0.0, measured}); // 予算を決め忘れた処理も、見落とさない
        }
        else
        {
            line->measured = measured;
        }
    }
    return lines;
}

bool AllMet(std::span<const BudgetLine> lines)
{
    return std::ranges::all_of(lines, &BudgetLine::IsMet);
}
