#include "Files.h"

#include "Error.h"
#include "Text.h"

#include <windows.h>

#include <array>
#include <fstream>
#include <stdexcept>

std::filesystem::path ExecutableFolder()
{
    std::array<wchar_t, 1024> path{};
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size())
    {
        ThrowLastError("GetModuleFileNameW");
    }
    return std::filesystem::path(path.data()).parent_path();
}

std::filesystem::path UserDataFolder()
{
    std::array<wchar_t, 1024> local{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local.data(), static_cast<DWORD>(local.size()));
    if (length == 0 || length >= local.size())
    {
        return ExecutableFolder();
    }
    const std::filesystem::path folder = std::filesystem::path(local.data()) / L"LearningD3D12";
    std::filesystem::create_directories(folder);
    return folder;
}

std::vector<std::byte> ReadFileBytes(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        throw std::runtime_error("ファイルを開けません: " + ToUtf8(path.native()));
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(file.tellg()));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
    {
        throw std::runtime_error("ファイルを読めません: " + ToUtf8(path.native()));
    }
    return bytes;
}
