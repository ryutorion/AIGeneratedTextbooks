#include "Files.h"

#include "Error.h"

#include <windows.h>

#include <array>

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
