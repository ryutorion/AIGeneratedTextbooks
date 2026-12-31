#include <iostream>
#include <stacktrace>

static void show() {
    std::cout << std::stacktrace::current() << '\n';
}

void inner(int n) {
    if (n == 0) {
        show();
    } else {
        inner(n - 1);
    }
}

int main() {
    inner(1);
}
