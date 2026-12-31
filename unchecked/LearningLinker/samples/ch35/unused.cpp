#include <windows.h>

#include <cstdio>

void used() {
    std::puts("used");
}

// どこからも呼ばれない。
void unused_leaf() {
    MessageBoxW(nullptr, L"never shown", L"unused", MB_OK);
}

// unused_leaf を呼ぶが、自分も呼ばれない。
void unused_root() {
    unused_leaf();
}

int main() {
    used();
}
