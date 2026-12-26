#include <windows.h>

// スレッドごとに1つずつ用意される変数。TLSディレクトリの題材になる。
thread_local int calls = 1;

// main より前に呼ばれるTLSコールバック。
static void NTAPI OnTls(PVOID, DWORD, PVOID) {}

#ifdef _M_IX86
#pragma comment(linker, "/INCLUDE:__tls_used /INCLUDE:_tls_cb")
#else
#pragma comment(linker, "/INCLUDE:_tls_used /INCLUDE:tls_cb")
#endif
#pragma const_seg(".CRT$XLB")
extern "C" const PIMAGE_TLS_CALLBACK tls_cb = OnTls;
#pragma const_seg()

// KERNEL32.Sleep への転送エクスポート。
#pragma comment(linker, "/EXPORT:ForwardedSleep=KERNEL32.Sleep")
// 名前を持たず、序数10だけで公開するエクスポート。
extern "C" int Secret() { return 42; }
#ifdef _M_IX86
#pragma comment(linker, "/EXPORT:_Secret,@10,NONAME")
#else
#pragma comment(linker, "/EXPORT:Secret,@10,NONAME")
#endif

extern "C" __declspec(dllexport) int Add(int a, int b) { return a + b + (++calls); }
extern "C" __declspec(dllexport) int counter = 7;
