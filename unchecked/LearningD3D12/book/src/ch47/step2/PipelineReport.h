#pragma once

#include "Device.h"

// 32種類のPSOを用意する時間を、スレッドの数と、キャッシュの条件を変えて比べる。
void ReportPipelines(const Device& device);
