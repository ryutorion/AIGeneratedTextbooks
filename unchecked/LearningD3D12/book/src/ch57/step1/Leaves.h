#pragma once

#include "Geometry.h"
#include "Image.h"

// 葉の付いた小枝の画像。葉の外は、不透明度が0。
Image MakeLeafImage();

// 小枝の画像を貼った、count枚の四角形を、直径1の球の中に散らした茂み。
MeshData MakeBush(int count);
