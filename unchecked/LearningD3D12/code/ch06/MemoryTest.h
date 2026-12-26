#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"

// ヒープの種類ごとに、VRAMとメインメモリのどちらが増えるかを表示する。
void ShowHeapLocations(const Device& device);

// CPUの値をVRAMへ送り、CPUへ戻して、同じ値かを確かめる。違っていれば例外を投げる。
void CopyRoundTrip(const Device& device, CommandQueue& queue, CommandContext& commands);

// CPUの読み書きとGPUのコピーの速さを測って表示する。
void MeasureBandwidth(const Device& device, CommandQueue& queue, CommandContext& commands);
