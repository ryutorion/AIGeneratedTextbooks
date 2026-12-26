#pragma once

#include "Device.h"

#include <cstddef>

// すべての方法を、同じ絵と同じ書き込み先で、rounds回ずつ測り、表をログに書く。ウィンドウは使わない。
void CompareLoadMethods(const Device& device, std::size_t rounds);
