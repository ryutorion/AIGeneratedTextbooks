#include "PixLibrary.h"

#include "Error.h"

#include <array>
#include <cwchar>
#include <stdexcept>
#include <utility>

using Microsoft::WRL::ComPtr;

std::filesystem::path FindPixFolder()
{
    std::array<wchar_t, 1024> programs{};
    const DWORD length = GetEnvironmentVariableW(L"ProgramFiles", programs.data(), static_cast<DWORD>(programs.size()));
    if (length == 0 || length >= programs.size())
    {
        throw std::runtime_error("ProgramFilesの場所が分かりません");
    }

    std::pair<int, int> newest{0, 0};
    std::filesystem::path result;
    const std::filesystem::path root = std::filesystem::path(programs.data()) / L"Microsoft PIX";
    std::error_code error; // PIXがなければ、繰り返しは0回になる
    for (const auto& entry : std::filesystem::directory_iterator(root, error))
    {
        std::pair<int, int> version{};
        // 2612.9より2612.15が新しい。文字のまま比べると、逆になる。
        if (swscanf_s(entry.path().filename().c_str(), L"%d.%d", &version.first, &version.second) == 2 &&
            version > newest && std::filesystem::exists(entry.path() / L"pixapi.dll"))
        {
            newest = version;
            result = entry.path();
        }
    }
    if (result.empty())
    {
        throw std::runtime_error("PIXが見つかりません");
    }
    return result;
}

ComPtr<IPixFactory> CreatePixFactory(const std::filesystem::path& folder)
{
    // pixapi.dllは、後からほかのDLLを名前だけで読む。このプロセスが探す場所に、PIXのフォルダーを加える。
    if (!SetDllDirectoryW(folder.c_str()))
    {
        ThrowLastError("SetDllDirectoryW");
    }
    const HMODULE library = LoadLibraryW((folder / L"pixapi.dll").c_str());
    if (!library)
    {
        ThrowLastError("LoadLibraryW(pixapi.dll)");
    }
    const auto create = reinterpret_cast<decltype(&PixCreateFactory)>(
        reinterpret_cast<void*>(GetProcAddress(library, "PixCreateFactory")));
    if (!create)
    {
        ThrowLastError("GetProcAddress(PixCreateFactory)");
    }
    ComPtr<IPixFactory> factory;
    ThrowIfFailed(create(IID_PPV_ARGS(&factory)), "PixCreateFactory");
    return factory;
}
