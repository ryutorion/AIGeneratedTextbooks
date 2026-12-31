#include "shapes.h"

int perimeter_score(int width, int height);

extern "C" int entry() {
    ++call_count;
    const int score = clamp(area(5, 10), 0, 30) + perimeter_score(5, 1);
    return call_count == 2 ? score : 1;
}
