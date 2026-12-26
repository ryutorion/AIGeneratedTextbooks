#pragma once

#include "Device.h"

#include <windows.h>

// 描画のキューと計算のキューの仕事を組み合わせ、続けて動かす場合と、重ねる場合の時間を比べて、ログに書く。
void ReportOverlap(const Device& device, UINT rounds);
