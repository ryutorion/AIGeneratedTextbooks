#include "shapes.h"

int perimeter_score(int width, int height) {
    ++call_count;
    return clamp(area(width, height) + 100, 0, 12);
}
