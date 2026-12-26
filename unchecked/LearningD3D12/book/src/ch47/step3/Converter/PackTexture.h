#pragma once

#include "PackedTexture.h"

#include <windows.h>
#include <dxgiformat.h>

#include <cstddef>
#include <filesystem>
#include <span>

// 圧縮していない画像を、範囲ごとに圧縮したファイルに変える。展開して、元と同じになることも確かめる。
void PackTexture(const std::filesystem::path& input, const std::filesystem::path& output, Compression compression);

// 256KBごとに、並べ替えとZstdで縮めた大きさの合計。ファイルは作らない。
std::size_t PackedSize(std::span<const std::byte> bytes, DXGI_FORMAT format);
