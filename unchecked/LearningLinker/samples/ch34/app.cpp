// clang-format off
#include <windows.h>
#include <VersionHelpers.h>  // windows.h より後でなければならない
// clang-format on

#include <cstdio>

int main() {
    // マニフェストで対応を宣言しないと、Windows 8 のふりをした答えが返る。
    std::printf("Windows 10 or later: %s\n", IsWindows10OrGreater() ? "yes" : "no");

    wchar_t text[64];
    if (LoadStringW(GetModuleHandleW(nullptr), 100, text, 64) == 0) {
        std::printf("string 100: not found\n");
    } else {
        std::printf("string 100: %ls\n", text);
    }
}
