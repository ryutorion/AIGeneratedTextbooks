#include <windows.h>

// dllimport を付けない宣言。windows.h の宣言には付いている。
extern "C" void my_exit(unsigned code);

extern "C" void entry() {
    static const char message[] = "Hello, World!\r\n";
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), message, sizeof(message) - 1, &written, nullptr);
    my_exit(42);
}
