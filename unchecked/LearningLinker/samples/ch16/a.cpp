#include "buffer.h"

int count_two();

extern "C" int entry() {
    return count(1) + count_two() / 2;
}
