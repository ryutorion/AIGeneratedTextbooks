#pragma once

// AddressSanitizer への手動のポイズニング。
// AddressSanitizer は、malloc / new で確保したメモリは監視するが、本書のアロケータが VirtualAlloc で
// 確保した領域の中の、どのブロックが使われていないかは知らない。アロケータ自身が、
//   ・解放した範囲を「毒入り」（poison）にする → そこへのアクセスはエラーとして報告される
//   ・確保した範囲の毒を抜く（unpoison）
// ことで、アロケータの中の解放済みのメモリへのアクセスも検出できるようになる。
// /fsanitize=address でビルドしたときだけ有効になり、それ以外では何もしない。

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#define GMEM_ASAN_ENABLED 1
#define GMEM_ASAN_POISON(ptr, size) ASAN_POISON_MEMORY_REGION((ptr), (size))
#define GMEM_ASAN_UNPOISON(ptr, size) ASAN_UNPOISON_MEMORY_REGION((ptr), (size))
#else
#define GMEM_ASAN_ENABLED 0
#define GMEM_ASAN_POISON(ptr, size) ((void)(ptr), (void)(size))
#define GMEM_ASAN_UNPOISON(ptr, size) ((void)(ptr), (void)(size))
#endif
