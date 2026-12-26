#pragma once

#include "TextureFile.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

// 圧縮した画像のファイル。範囲ごとに別々に圧縮してあり、どれからでも展開できる。

enum class Compression : std::uint32_t
{
    None,
    GDeflate,
    Zstd,
    ZstdShuffled, // BC7のブロックを、GACLで並べ替えてからZstdで縮めた物
};

struct PackedChunk
{
    TextureChunk range;                          // 展開した後の置き場所
    std::uint64_t offset = 0;                    // このファイルの中の位置
    std::uint32_t size = 0;                      // このファイルの中の長さ
    Compression compression = Compression::None; // 縮まなかった範囲は、そのまま入れる
};

struct PackedTexture
{
    TextureInfo info; // 圧縮する前のファイルと同じ
    std::vector<PackedChunk> chunks;
};

// 見出しだけを読む。中身は、chunksの位置から読む。
PackedTexture LoadPackedTexture(const std::filesystem::path& path);

// 書く。chunksのoffsetとsizeは、dataの順に決め直す。
void SavePackedTexture(const std::filesystem::path& path, PackedTexture texture,
                       std::span<const std::vector<std::byte>> data);
