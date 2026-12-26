#include <cstdio>
#include <stdexcept>

extern "C" __declspec(dllimport) int Add(int, int);

int main() {
    try {
        if (Add(1, 2) == 0) throw std::runtime_error("zero");
        std::printf("%d\n", Add(3, 4));
    } catch (const std::exception& e) {
        std::puts(e.what());
    }
}
