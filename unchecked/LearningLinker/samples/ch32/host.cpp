#include <windows.h>

#include <cstdio>

int main() {
    const HMODULE module = LoadLibraryW(L"math.dll");
    if (!module) {
        std::printf("LoadLibrary failed: %lu\n", GetLastError());
        return 1;
    }
    const auto add = reinterpret_cast<int (*)(int, int)>(GetProcAddress(module, "add"));
    const auto answer = reinterpret_cast<int*>(GetProcAddress(module, "answer"));
    const auto twice = reinterpret_cast<int (*)(int)>(GetProcAddress(module, "?twice@@YAHH@Z"));
    if (!add || !answer || !twice) {
        std::printf("GetProcAddress failed: %lu\n", GetLastError());
        return 1;
    }
    std::printf("add(20, 22) = %d, answer = %d, twice(21) = %d\n", add(20, 22), *answer, twice(21));
    std::printf("hidden: %s\n", GetProcAddress(module, "hidden") ? "found" : "not found");
    FreeLibrary(module);
}
