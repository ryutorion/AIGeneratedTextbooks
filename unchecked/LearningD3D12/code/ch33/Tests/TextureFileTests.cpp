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

    TEST_METHOD(RejectsTruncatedFile)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "RejectsTruncatedFile.texture";
        SaveTextureFile(path, std::vector{MakeImage(100, 3, 1)});
        std::filesystem::resize_file(path, TextureFile::Alignment);
        Assert::ExpectException<std::runtime_error>([&] { TextureFile file(path); });
        std::filesystem::remove(path);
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
