#pragma once

#include "DirectStorageLoader.h"
#include "PackedTexture.h"
#include "TextureLoader.h"

#include <filesystem>
#include <memory>
#include <span>

// 絵を読む方法。
struct LoadMethod
{
    bool useDirectStorage = false;
    Compression compression = Compression::None;
    Decompressor decompressor = Decompressor::Gpu;
};

// 本書で試すすべての方法。先頭が、起動したときの方法。
std::span<const LoadMethod> AllLoadMethods();

// DirectStorageの設定はプロセスに1つなので、前の係を壊してから呼ぶこと。
std::unique_ptr<TextureLoader> CreateTextureLoader(const Device& device, const LoadMethod& method);

// ビルドのときに作った絵。圧縮したファイルは、この後ろに拡張子が付く。
std::filesystem::path PicturePath(int number);
