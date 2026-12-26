#pragma once

#include "PackedTexture.h"

#include <filesystem>

// 圧縮していない画像を、範囲ごとに圧縮したファイルに変える。展開して、元と同じになることも確かめる。
void PackTexture(const std::filesystem::path& input, const std::filesystem::path& output, Compression compression);
