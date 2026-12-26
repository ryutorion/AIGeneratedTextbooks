#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>

// EXEがあるフォルダー。実行したときの場所に左右されないよう、ファイルはここから探す。
std::filesystem::path ExecutableFolder();

// このアプリ専用の、書き込めるフォルダー。なければ作る。環境変数がなければ、EXEのフォルダー。
std::filesystem::path UserDataFolder();

// ファイルの中身を、すべて読む。
std::vector<std::byte> ReadFileBytes(const std::filesystem::path& path);
