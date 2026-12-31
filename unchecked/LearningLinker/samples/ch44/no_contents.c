// 例外の表のセクションに、初期値のない変数を置く。大きさだけがあって、中身がない。
#pragma bss_seg(".pdata")
char table[12];
#pragma bss_seg()
int entry(void) { return table[0]; }
