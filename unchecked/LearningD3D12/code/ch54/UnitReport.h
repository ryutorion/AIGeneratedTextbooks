#pragma once

#include "Device.h"

#include <windows.h>

// 狙ったユニットの負荷を1つずつ動かし、1秒あたりの仕事の量をログに書く。ウィンドウは使わない。
void ReportUnits(const Device& device, UINT rounds);
