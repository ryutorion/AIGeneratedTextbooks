#pragma once

void fill(char* buffer, int size, char value);

// スタックを使う関数には、.pdata と .xdata が付く。
inline int count(char value) {
    char buffer[21];
    fill(buffer, sizeof(buffer), value);
    int total = 0;
    for (char c : buffer) total += c;
    return total;
}
