#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"

// 奇数をGPUに計算させ、CPUで読んで確かめる。
void ComputeNumbers(const Device& device, CommandQueue& queue, CommandContext& commands);
