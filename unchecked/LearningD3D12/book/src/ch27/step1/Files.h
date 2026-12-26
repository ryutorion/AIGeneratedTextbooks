#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>

// EXEがあるフォルダー。実行したときの場所に左右されないよう、ファイルはここから探す。
std::filesystem::path ExecutableFolder();

// ファイルの中身を、すべて読む。
std::vector<std::byte> ReadFileBytes(const std::filesystem::path& path);
