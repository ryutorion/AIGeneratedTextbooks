#pragma once

#include "Image.h"

#include <windows.h>
#include <dxgiformat.h>

#include <filesystem>
#include <span>
#include <vector>

// 外部のtexconv.exeを使い、すべての段を別の形式に変える。pixelsには、変えた後の単位が隙間なく並ぶ。
// 途中のファイルは、workの下に作って消す。workは、呼び出しごとに別の名前にすること。
std::vector<Image> ConvertFormat(const std::filesystem::path& texconv, const std::filesystem::path& work,
                                 std::span<const Image> mips, DXGI_FORMAT from, DXGI_FORMAT to);
