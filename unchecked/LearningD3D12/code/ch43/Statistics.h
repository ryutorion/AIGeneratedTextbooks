#pragma once

#include <vector>

// くり返し測った値の要約。
struct Summary
{
    double median = 0.0;  // 小さい順に並べた、真ん中の値
    double smallest = 0.0;
    double largest = 0.0;
};

// 空の一覧を渡すと、例外を投げる。
Summary Summarize(std::vector<double> values);

// 小さいほうからpercentパーセントの位置にある値。100なら最大の値。空の一覧を渡すと、例外を投げる。
double Percentile(std::vector<double> values, double percent);
