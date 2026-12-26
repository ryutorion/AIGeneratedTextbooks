#pragma once

#include <chrono>

// 前の演習からの時間を渡す。次の演習まで、あと何秒待つべきかを返す。待たなくてよければ0。
std::chrono::seconds RemainingWait(std::chrono::seconds sinceLast);

// GPUを止めてよいかを、キーボードで尋ねる。人がその場で答えない限り、falseを返す。
bool ConfirmGpuHang();
