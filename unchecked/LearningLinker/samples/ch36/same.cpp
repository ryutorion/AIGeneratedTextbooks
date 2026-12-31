#include <cstdio>
#include <vector>

template <typename T>
__declspec(noinline) T* find(std::vector<T*>& items, T* value) {
    for (T* item : items) {
        if (item == value) return item;
    }
    return nullptr;
}

template <int N>
struct Item {};

template <int N>
int test() {
    static Item<N> a, b;
    std::vector<Item<N>*> items = {&a, &b};
    return find(items, &b) == &b;
}

__declspec(noinline) int first(int x) {
    return x * 3 + 1;
}

__declspec(noinline) int second(int x) {
    return x * 3 + 1;
}

int main() {
    std::printf("found: %d\n", test<1>() + test<2>() + test<3>() + test<4>());
    std::printf("%d %d, same address: %d\n", first(1), second(1), &first == &second);

    int (*volatile p)(int) = first;
    int (*volatile q)(int) = second;
    std::printf("same address through pointers: %d\n", p == q);
}
