#include "SymbolStore.h"

#include "CrashContext.h"
#include "Files.h"
#include "Shader.h"
#include "Text.h"

#include <stdexcept>

std::filesystem::path StoreSymbols(const std::filesystem::path& build, const std::filesystem::path& store)
{
    const std::filesystem::path executable = build / L"Renderer.exe";
    const std::filesystem::path folder = store / ExecutableIdOf(ReadFileBytes(executable));
    if (std::filesystem::exists(folder))
    {
        return folder;
    }

    // 途中で失敗した物を、完成品と間違えないように、別の名前で作ってから変える。
    const std::filesystem::path temporary = store / L"writing";
    std::filesystem::remove_all(temporary);
    std::filesystem::create_directories(temporary);
    std::filesystem::copy_file(executable, temporary / L"Renderer.exe");
    std::filesystem::copy_file(build / L"Renderer.pdb", temporary / L"Renderer.pdb");
    std::filesystem::copy(build / L"Shaders", temporary / L"Shaders");
    std::filesystem::rename(temporary, folder);
    return folder;
}

std::map<std::string, std::string> ReadShaderNames(const std::filesystem::path& folder)
{
    std::map<std::string, std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(folder))
    {
        if (entry.path().extension() == L".cso")
        {
            names[ToUtf8(ShaderHash(ReadFileBytes(entry.path())))] = ToUtf8(entry.path().stem().native());
        }
    }
    return names;
}
