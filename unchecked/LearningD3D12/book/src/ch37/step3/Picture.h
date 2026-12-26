#pragma once

#include "Image.h"

#include <vector>

// 番号を大きく描いた、正方形の絵を作る。番号ごとに色と模様が違い、画用紙のような細かいむらがある。
Image MakePicture(int number, UINT size);

// 1×1になるまで、縦も横も半分にし続ける。戻り値の先頭は、元の絵。sizeは2の累乗であること。
std::vector<Image> MakeMips(Image image);
