#include <windows.h>

extern "C" void entry() {
    static const char message[] = "Hello, World!\r\n";
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), message, sizeof(message) - 1, &written, nullptr);
    ExitProcess(42);
}
