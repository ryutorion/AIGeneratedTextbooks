#pragma once

#include "Device.h"

// GPUを途中で止められる細かさと、TDRの待ち時間の設定を調べて、ログに書く。設定は変えない。
void ReportTimeout(const Device& device);
