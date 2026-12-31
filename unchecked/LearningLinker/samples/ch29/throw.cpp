#include <cstdio>
#include <stdexcept>

struct Guard {
    ~Guard() { std::puts("destructor"); }
};

void fail() {
    Guard guard;
    throw std::runtime_error("something failed");
}

int main() {
    try {
        fail();
    } catch (const std::exception& e) {
        std::printf("caught: %s\n", e.what());
        return 42;
    }
}
