#include "Statistics.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

Summary Summarize(std::vector<double> values)
{
    if (values.empty())
    {
        throw std::invalid_argument("測った値がありません");
    }
    std::ranges::sort(values);
    const std::size_t half = values.size() / 2;
    const double median = values.size() % 2 == 1 ? values[half] : (values[half - 1] + values[half]) / 2.0;
    return {median, values.front(), values.back()};
}

double Percentile(std::vector<double> values, double percent)
{
    if (values.empty() || percent < 0.0 || percent > 100.0)
    {
        throw std::invalid_argument("測った値がないか、割合が0から100の範囲にありません");
    }
    std::ranges::sort(values);
    const double rank = std::ceil(percent / 100.0 * static_cast<double>(values.size())); // 何番目か。1から数える
    return values[static_cast<std::size_t>(std::max(rank, 1.0)) - 1];
}
