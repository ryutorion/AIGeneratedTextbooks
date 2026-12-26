#include "PackedTexture.h"

#include <CppUnitTest.h>

#include <filesystem>
#include <stdexcept>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(PackedTextureTests)
{
public:
    TEST_METHOD(ReadsBackChunkTable)
    {
        const std::filesystem::path path = Save("ReadsBackChunkTable.zstd");
        const PackedTexture texture = LoadPackedTexture(path);
        Assert::AreEqual(std::size_t{3}, texture.chunks.size());
        Assert::AreEqual(100u, texture.chunks[1].size);
        Assert::AreEqual(texture.chunks[0].offset + 1000, texture.chunks[1].offset);
        Assert::IsTrue(texture.chunks[2].compression == Compression::None);
        Assert::AreEqual(texture.chunks[2].offset + 16384, std::uint64_t{std::filesystem::file_size(path)});
        std::filesystem::remove(path);
    }

    TEST_METHOD(RejectsTruncatedPackedFile)
    {
        const std::filesystem::path path = Save("RejectsTruncatedPackedFile.zstd");
        std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
        Assert::ExpectException<std::runtime_error>([&] { LoadPackedTexture(path); });
        std::filesystem::remove(path);
    }

private:
    // 128×128と64×64の、2段の画像。中身は何でもよい。
    static std::filesystem::path Save(const char* name)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
        std::vector<Image> mips;
        for (const UINT size : {128u, 64u})
        {
            mips.push_back({size, size, std::vector<std::byte>(std::size_t{size} * size * Image::BytesPerPixel)});
        }
        SaveTextureFile(path, mips);
        PackedTexture texture{.info = TextureFile(path).Info()};
        for (const TextureChunk& range : SplitTexture(texture.info, 32768))
        {
            texture.chunks.push_back({.range = range, .compression = Compression::Zstd});
        }
        texture.chunks[2].compression = Compression::None;
        const std::vector<std::vector<std::byte>> data{std::vector<std::byte>(1000), std::vector<std::byte>(100),
                                                       std::vector<std::byte>(16384)};
        SavePackedTexture(path, texture, data);
        return path;
    }
};
