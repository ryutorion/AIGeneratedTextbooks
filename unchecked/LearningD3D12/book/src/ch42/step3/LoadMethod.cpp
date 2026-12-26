#include "LoadMethod.h"

#include "Files.h"
#include "ReadFileLoader.h"

#include <array>
#include <cstddef>
#include <format>

namespace
{
constexpr std::size_t ReadFileThreadCount = 4;

constexpr std::array Methods{
    LoadMethod{true, Compression::GDeflate, Decompressor::Gpu},
    LoadMethod{true, Compression::GDeflate, Decompressor::Cpu},
    LoadMethod{true, Compression::Zstd, Decompressor::Gpu},
    LoadMethod{true, Compression::Zstd, Decompressor::Cpu},
    LoadMethod{true, Compression::ZstdShuffled, Decompressor::Gpu},
    LoadMethod{true, Compression::ZstdShuffled, Decompressor::Cpu},
    LoadMethod{true, Compression::None},
    LoadMethod{false},
};
} // namespace

std::span<const LoadMethod> AllLoadMethods()
{
    return Methods;
}

std::unique_ptr<TextureLoader> CreateTextureLoader(const Device& device, const LoadMethod& method)
{
    if (method.useDirectStorage)
    {
        return std::make_unique<DirectStorageLoader>(device, method.compression, method.decompressor);
    }
    return std::make_unique<ReadFileLoader>(device, ReadFileThreadCount);
}

std::filesystem::path PicturePath(int number)
{
    // EXEはcode/章/bin/構成にあるので、3つ上がcodeになる。
    return ExecutableFolder() / L"../../../pictures" / std::format(L"{:02}.bc7", number);
}
