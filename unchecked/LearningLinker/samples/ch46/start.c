int sum(int a, int b);

// Linuxには、CRTなしで呼べる ExitProcess がない。システムコールで終了する。
void _start(void) {
    __asm__ volatile("syscall" : : "a"(60L), "D"((long)sum(40, 2)));
}
