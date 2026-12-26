#include "Statistics.h"

#include <algorithm>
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
