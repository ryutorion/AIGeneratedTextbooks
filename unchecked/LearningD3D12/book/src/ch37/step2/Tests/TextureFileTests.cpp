#include "TextureFile.h"

#include <CppUnitTest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(TextureFileTests)
{
public:
    TEST_METHOD(ReadsBackEachMip)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "ReadsBackEachMip.texture";
        std::vector<Image> mips{MakeImage(100, 3, 1), MakeImage(50, 1, 2)};
        SaveTextureFile(path, mips);
        for (const bool useCache : {true, false})
        {
            const TextureFile file(path, useCache);
            Assert::AreEqual(2u, file.Info().mipCount);
            const TextureMip& mip = file.Info().mips[0];
            Assert::AreEqual(512u, mip.rowPitch); // 400バイトを、256の倍数に切り上げる
            std::vector<std::byte> buffer(2 * TextureFile::Alignment);
            std::byte* aligned = buffer.data() + TextureFile::Alignment -
                                 reinterpret_cast<std::uintptr_t>(buffer.data()) % TextureFile::Alignment;
            file.Read(mip.offset, {aligned, TextureFile::Alignment});
            for (std::size_t row = 0; row < 3; ++row)
            {
                Assert::IsTrue(std::equal(aligned + row * 512, aligned + row * 512 + 400, mips[0].pixels.data() + row * 400));
            }
        }
        std::filesystem::remove(path);
    }

    TEST_METHOD(StoresBlockRowsOfBc7)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "StoresBlockRowsOfBc7.texture";
        // 128×128は32×32個、2×2は1個のブロックになる
        const std::vector<Image> mips{{128, 128, std::vector<std::byte>(32 * 32 * 16)}, {2, 2, std::vector<std::byte>(16)}};
        SaveTextureFile(path, mips, DXGI_FORMAT_BC7_UNORM_SRGB);
        {
            const TextureFile file(path);
            Assert::AreEqual(512u, file.Info().mips[0].rowPitch);
            Assert::AreEqual(32u, file.Info().mips[0].rowCount);
            Assert::AreEqual(1u, file.Info().mips[1].rowCount);
        }
        std::filesystem::remove(path);
    }

    TEST_METHOD(RejectsTruncatedFile)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "RejectsTruncatedFile.texture";
        SaveTextureFile(path, std::vector{MakeImage(100, 3, 1)});
        std::filesystem::resize_file(path, TextureFile::Alignment);
        Assert::ExpectException<std::runtime_error>([&] { TextureFile file(path); });
        std::filesystem::remove(path);
    }

    TEST_METHOD(SplitsLargeMipsAndMergesSmallOnes)
    {
        const TextureInfo info{.mipCount = 3,
                               .fileSize = 348160,
                               .mips = {{{256, 256, 1024, 256, 4096, 262144},
                                         {128, 128, 512, 128, 266240, 65536},
                                         {64, 64, 256, 64, 331776, 16384}}}};
        const std::vector<TextureChunk> chunks = SplitTexture(info, 100 * 1024);
        Assert::AreEqual(std::size_t{4}, chunks.size());
        Assert::AreEqual(200u, chunks[2].firstRow); // 100行、100行、残りの56行
        Assert::AreEqual(56u, chunks[2].rowCount);
        Assert::AreEqual(2u, chunks[3].mipCount); // 残りの2段は、まとめて1つ
        std::uint64_t next = 4096;
        for (const TextureChunk& chunk : chunks)
        {
            Assert::AreEqual(next, chunk.offset); // 隙間も重なりもない
            next += chunk.size;
        }
        Assert::AreEqual(info.fileSize, next);
    }

private:
    static Image MakeImage(UINT width, UINT height, unsigned seed)
    {
        Image image{.width = width, .height = height};
        for (std::size_t i = 0; i < std::size_t{width} * height * Image::BytesPerPixel; ++i)
        {
            image.pixels.push_back(static_cast<std::byte>(i * 7 + seed));
        }
        return image;
    }
};
