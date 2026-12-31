// CRTの代わりに使う、最小のランタイム。
#include <stddef.h>

// 浮動小数点を使うオブジェクトが参照する印。値は使われない。
extern "C" int _fltused = 0;

// コンパイラーが用意している関数ではなく、ここに書く関数を使う。
#pragma function(memset, memcpy)

extern "C" void __stosb(unsigned char*, unsigned char, size_t);
extern "C" void __movsb(unsigned char*, const unsigned char*, size_t);
#pragma intrinsic(__stosb, __movsb)

// ループで書くと、最適化で memset の呼び出しに戻されることがある。
extern "C" void* memset(void* target, int value, size_t size) {
    __stosb(static_cast<unsigned char*>(target), static_cast<unsigned char>(value), size);
    return target;
}

extern "C" void* memcpy(void* target, const void* source, size_t size) {
    __movsb(static_cast<unsigned char*>(target), static_cast<const unsigned char*>(source), size);
    return target;
}
