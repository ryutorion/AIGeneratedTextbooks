#pragma once

#include "Device.h"

#include <span>
#include <string_view>

// クラッシュ解析の練習。namesの2番目で種類を選ぶ。例: Renderer.exe drill loop
// GPUを止めるので、実行する人に確認してから始める。safeを付けると、同じ処理を、止まらない値で動かす。
void RunCrashDrill(const Device& device, std::span<const std::string_view> arguments);
