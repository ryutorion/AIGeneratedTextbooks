#pragma once

#include <filesystem>

// EXEがあるフォルダー。実行したときの場所に左右されないよう、ファイルはここから探す。
std::filesystem::path ExecutableFolder();
