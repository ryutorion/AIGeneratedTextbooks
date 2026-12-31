#include <cstdio>

int divide(int a, int b) {
    return a / b;
}

int main(int argc, char**) {
    std::printf("%d\n", divide(10, argc - 1));
}
