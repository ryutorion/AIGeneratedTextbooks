#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"

// 奇数をGPUに計算させ、CPUで読んで確かめる。
void ComputeNumbers(const Device& device, CommandQueue& queue, CommandContext& commands);

// 各スレッドが、どのウェーブの何番目のレーンで動いたかを表示する。
void ShowLanes(const Device& device, CommandQueue& queue, CommandContext& commands);
