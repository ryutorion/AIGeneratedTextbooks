#include "DumpReader.h"
#include "PixLibrary.h"
#include "SymbolStore.h"

#include "Text.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <map>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
void PrintUsage()
{
    std::println("使い方:");
    std::println("  Triage store ビルドのフォルダー 保管場所");
    std::println("  Triage sort  ダンプのフォルダー 保管場所");
}

// フォルダーの中のダンプを、すべて読んで、種類ごとに数える。
void SortDumps(const std::filesystem::path& folder, const std::filesystem::path& store)
{
    const std::filesystem::path pix = FindPixFolder();
    std::println("PIX         : {}", ToUtf8(pix.native()));
    const Microsoft::WRL::ComPtr<IPixFactory> factory = CreatePixFactory(pix);

    std::map<std::string, std::vector<std::string>> buckets; // 種類から、ファイルの名前へ
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
    {
        if (entry.path().extension() != L".dxdmp")
        {
            continue;
        }
        const std::string name = ToUtf8(entry.path().filename().native());
        try
        {
            const DumpReport report = ReadDump(factory.Get(), entry.path(), store);
            std::println("{}", name);
            std::println("  EXE {}、ドライバー {}", report.executable, report.driver);
            std::println("  {}", report.summary);
            buckets[MakeBucketKey(report.facts)].push_back(name);
        }
        catch (const std::exception& error)
        {
            // 1つが壊れていても、残りを続ける。読めなかったことも、種類として数える。
            std::println("{}: {}", name, error.what());
            buckets["読めない"].push_back(name);
        }
    }

    std::vector<std::pair<std::string, std::vector<std::string>>> sorted(buckets.begin(), buckets.end());
    std::ranges::stable_sort(sorted, std::ranges::greater{}, [](const auto& bucket) { return bucket.second.size(); });
    std::println("種類        : {}個", sorted.size());
    for (const auto& [key, names] : sorted)
    {
        std::println("  {}件  {}  例: {}", names.size(), key, names.front());
    }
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
        if (command == L"sort" && argc == 4)
        {
            SortDumps(argv[2], argv[3]);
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
