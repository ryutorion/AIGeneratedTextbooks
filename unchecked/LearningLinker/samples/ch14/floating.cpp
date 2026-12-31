// 浮動小数点の計算をする。
static double half(double x) {
    return x * 0.5;
}

extern "C" int entry() {
    volatile double value = 84.0;
    return static_cast<int>(half(value));
}
