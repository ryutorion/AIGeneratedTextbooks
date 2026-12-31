#include <cstdint>
#include <cstdio>
#include <thread>

thread_local int counter = 7;
alignas(64) thread_local char buffer[64] = "aligned";

void show(const char* name) {
    counter++;
    std::printf("%s: counter = %d, buffer = \"%s\", aligned = %d\n", name, counter, buffer,
                reinterpret_cast<std::uintptr_t>(buffer) % 64 == 0);
}

int main() {
    show("main  ");
    std::thread(show, "thread").join();
    show("main  ");
}
