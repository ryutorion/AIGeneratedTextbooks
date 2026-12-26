#include "Gltf.h"
#include "MeshOptimizer.h"
#include "ModelFile.h"
#include "PackTexture.h"
#include "Picture.h"
#include "TextureFile.h"
#include "WorkerPool.h"

#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <print>
#include <string_view>
#include <thread>

namespace
{
constexpr int PictureCount = 48;
constexpr UINT PictureSize = 2048;

// glTFを、本書の独自形式に変換する。
void ConvertModel(const wchar_t* input, const wchar_t* output)
{
    Model model = LoadGltf(input);
    for (ModelPart& part : model.parts)
    {
        const float before = CacheMissesPerTriangle(part.mesh.indices, 32);
        OptimizeMesh(part.mesh);
        std::println("  三角形{}個: 1つあたりの頂点の計算 {:.2f}回 → {:.2f}回", part.mesh.indices.size() / 3, before,
                     CacheMissesPerTriangle(part.mesh.indices, 32));
    }
    SaveModel(model, output);
}

// 読めなければ、ないか、形式が古い。
bool IsReadable(const std::filesystem::path& path, Compression compression)
{
    try
    {
        if (compression == Compression::None)
        {
            const TextureFile file(path);
        }
        else
        {
            LoadPackedTexture(path);
        }
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

// まだないファイルを作る。別の名前で書き終えてから、名前を変える。途中で止まっても、壊れたファイルが残らない。
template <typename Write> bool MakeFile(const std::filesystem::path& path, Compression compression, const Write& write)
{
    if (IsReadable(path, compression))
    {
        return false;
    }
    std::filesystem::path temporary = path;
    temporary += std::format(".{}", GetCurrentProcessId());
    write(temporary);
    std::filesystem::rename(temporary, path);
    return true;
}

// 通路に飾る絵と、それを圧縮した物を、まだない分だけ作る。全章で共有する。
void MakePictures(const std::filesystem::path& folder)
{
    std::filesystem::create_directories(folder);
    std::atomic<int> madeCount = 0;
    WorkerPool workers(std::thread::hardware_concurrency() - 1);
    workers.Run(PictureCount,
                [&](std::size_t i)
                {
                    const std::filesystem::path path = folder / std::format("{:02}.texture", i);
                    madeCount += MakeFile(path, Compression::None,
                                          [&](const std::filesystem::path& output)
                                          {
                                              const Image picture = MakePicture(static_cast<int>(i), PictureSize);
                                              SaveTextureFile(output, MakeMips(picture));
                                          });
                    for (const Compression compression : {Compression::GDeflate, Compression::Zstd})
                    {
                        std::filesystem::path packed = path;
                        packed.replace_extension(compression == Compression::Zstd ? ".zstd" : ".gdeflate");
                        madeCount += MakeFile(packed, compression, [&](const std::filesystem::path& output)
                                              { PackTexture(path, output, compression); });
                    }
                });
    std::println("  絵のファイルを{}個作りました", madeCount.load());
}
} // namespace

// ビルドの途中で、自動的に呼ばれる。
int wmain(int argc, wchar_t* argv[])
{
    try
    {
        if (argc == 4 && argv[1] == std::wstring_view(L"model"))
        {
            ConvertModel(argv[2], argv[3]);
        }
        else if (argc == 3 && argv[1] == std::wstring_view(L"pictures"))
        {
            MakePictures(argv[2]);
        }
        else
        {
            std::println("使い方: Converter.exe model 入力.gltf 出力.model");
            std::println("        Converter.exe pictures 出力フォルダー");
            return EXIT_FAILURE;
        }
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        // 「error 番号:」の形で書くと、Visual Studioのエラー一覧に載る。
        std::println("Converter : error CV0001: {}", error.what());
        return EXIT_FAILURE;
    }
}
