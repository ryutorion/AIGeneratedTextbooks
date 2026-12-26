#include "SymbolStore.h"

#include "Text.h"

#include <windows.h>

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <print>
#include <string_view>

namespace
{
void PrintUsage()
{
    std::println("使い方:");
    std::println("  Triage store ビルドのフォルダー 保管場所");
}
} // namespace

int wmain(int argc, wchar_t* argv[])
{
    SetConsoleOutputCP(CP_UTF8);
    try
    {
        const std::wstring_view command = argc >= 2 ? argv[1] : L"";
        if (command == L"store" && argc == 4)
        {
            const std::filesystem::path folder = StoreSymbols(argv[2], argv[3]);
            std::println("保管しました: {}", ToUtf8(folder.native()));
            std::println("シェーダー  : {}個", ReadShaderNames(folder / L"Shaders").size());
            return EXIT_SUCCESS;
        }
        PrintUsage();
        return EXIT_FAILURE;
    }
    catch (const std::exception& error)
    {
        std::println("{}", error.what());
        return EXIT_FAILURE;
    }
}
