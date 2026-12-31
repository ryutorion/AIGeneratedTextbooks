// 初期値のない1GBの変数を、初期値のある変数より前に置く。
#pragma section(".data$b", read, write)
char big[0x40000000];
__declspec(allocate(".data$b")) int last = 42;

int entry(void) { return last + big[0]; }
