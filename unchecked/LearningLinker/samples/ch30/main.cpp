#include <cstdio>
#include <string>

std::string make_name();

int main() {
    std::printf("%s\n", make_name().c_str());
}
