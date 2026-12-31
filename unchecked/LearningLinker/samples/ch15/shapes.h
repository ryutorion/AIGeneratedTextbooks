#pragma once

// 使ったソースファイルごとに、実体が作られる。
template <typename T>
T clamp(T value, T low, T high) {
    return value < low ? low : value > high ? high : value;
}

inline int area(int width, int height) {
    return width * height;
}

inline int call_count = 0;
