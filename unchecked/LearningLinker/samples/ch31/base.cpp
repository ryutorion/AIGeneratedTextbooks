#include <cstdio>

extern "C" char __ImageBase;  // リンカーが定義する、イメージの先頭

const char* const colors[] = {"red", "green", "blue"};

int main() {
    std::printf("base: %p\n", &__ImageBase);
    for (const char* color : colors) std::puts(color);
}
