// 再配置、COMDAT、TLS、例外の情報、定数を、1つずつ含む。ライブラリは使わない。
extern "C" unsigned _tls_index = 0;
extern "C" int _fltused = 0;

__declspec(thread) int per_thread = 1;
#pragma section(".CRT$XLA", read)
__declspec(allocate(".CRT$XLA")) __declspec(selectany) extern const void* const callbacks = nullptr;

int table[4] = {1, 2, 3, 4};
int zeros[100];

template <typename T>
__declspec(noinline) T twice(T value) {
    volatile char buffer[64];
    buffer[0] = static_cast<char>(value);
    return value + value + buffer[0];
}

struct Shape {
    virtual int area() const { return 1; }
};
struct Square : Shape {
    int area() const override { return 4; }
};
__declspec(noinline) int area(const Shape& shape) {
    return shape.area();
}

extern "C" __declspec(dllexport) int entry() {
    Square square;
    return twice(table[1]) + static_cast<int>(twice(2.5)) + area(square) + zeros[3] + per_thread;
}
