#include "buffer.h"

void fill(char* buffer, int size, char value) {
    // volatile は、このループを memset の呼び出しに変えさせないため（第14章）。
    for (int i = 0; i < size; ++i) static_cast<volatile char*>(buffer)[i] = value;
}

int count_two() {
    return count(2);
}
