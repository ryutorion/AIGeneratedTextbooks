#pragma once

#include <filesystem>

// 何枚かの絵を、いくつかの方法で変え、大きさと品質を表にして出す。作業用のフォルダーは、終わると消す。
void CompareFormats(const std::filesystem::path& work, const std::filesystem::path& texconv);
