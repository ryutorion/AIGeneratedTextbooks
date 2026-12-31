// 悪い例：ファイルの内容を検査せずに構造体として参照する。
#include <windows.h>

#include <fstream>
#include <iterator>
#include <print>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});

    auto* header = reinterpret_cast<const IMAGE_FILE_HEADER*>(bytes.data());
    auto* sections = reinterpret_cast<const IMAGE_SECTION_HEADER*>(header + 1);
    for (int i = 0; i < header->NumberOfSections; ++i) {
        std::println("{}: size {:X}", i + 1, sections[i].SizeOfRawData);
    }
}
