#pragma once

#include "Model.h"

#include <filesystem>

// 本書の独自形式。そのままGPUへ送れる並びで置くので、読むときに計算が要らない。
// 並び: 見出し、材質、形、置く場所、すべての頂点、すべてのインデックス。
void SaveModel(const Model& model, const std::filesystem::path& path);
Model LoadModel(const std::filesystem::path& path);
