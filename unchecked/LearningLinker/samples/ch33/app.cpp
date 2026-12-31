#include <cstdio>

extern "C" __declspec(dllimport) int add(int a, int b);
extern "C" __declspec(dllimport) int answer;
int twice(int value);  // dllimport を付けなくても、関数なら呼び出せる

int main() {
    std::printf("add(20, 22) = %d, answer = %d, twice(21) = %d\n", add(20, 22), answer, twice(21));
}
