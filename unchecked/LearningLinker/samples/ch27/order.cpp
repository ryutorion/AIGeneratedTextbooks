#include <cstdio>
#include <cstdlib>

struct Global {
    Global() { std::puts("constructor"); }
    ~Global() { std::puts("destructor"); }
};

Global global;

int main() {
    std::atexit([] { std::puts("atexit"); });
    std::puts("main");
}
