#include <algorithm>
#include <print>
#include <vector>

int main() {
    std::vector<int> numbers = {3, 1, 2};
    std::ranges::sort(numbers);
    std::println("sorted: {}", numbers);
}
