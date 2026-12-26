#include "BlockCompress.h"
#include "CompareFormats.h"
#include "Gltf.h"
#include "MeshOptimizer.h"
#include "ModelFile.h"
#include "PackTexture.h"
#include "Picture.h"
#include "TextureFile.h"
#include "WorkerPool.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <print>
#include <semaphore>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
constexpr int PictureCount = 48;
constexpr UINT PictureSize = 2048;

struct PackedKind
{
    Compression compression = Compression::None;
    const char* extension = "";
};
constexpr std::array PackedKinds{PackedKind{Compression::GDeflate, ".gdeflate"}, PackedKind{Compression::Zstd, ".zstd"},
                                 PackedKind{Compression::ZstdShuffled, ".gacl"}};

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

// 通路に飾る絵を、BC7に変え、3つの方法で圧縮する。まだない分だけを作り、全章で共有する。
void MakePictures(const std::filesystem::path& folder, const std::filesystem::path& texconv)
{
    std::filesystem::create_directories(folder);
    std::atomic<int> madeCount = 0;
    WorkerPool workers(std::thread::hardware_concurrency() - 1);
    std::counting_semaphore<> gpuSlots(4); // texconvはGPUを使うので、同時に動かす数を抑える
    workers.Run(PictureCount,
                [&](std::size_t i)
                {
                    const std::filesystem::path path = folder / std::format("{:02}.bc7", i);
                    madeCount += MakeFile(path, Compression::None,
                                          [&](const std::filesystem::path& output)
                                          {
                                              const std::vector<Image> mips =
                                                  MakeMips(MakePicture(static_cast<int>(i), PictureSize));
                                              std::filesystem::path work = output;
                                              work += ".work";
                                              gpuSlots.acquire();
                                              const std::vector<Image> blocks =
                                                  ConvertFormat(texconv, work, mips, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                                                                DXGI_FORMAT_BC7_UNORM_SRGB);
                                              gpuSlots.release();
                                              SaveTextureFile(output, blocks, DXGI_FORMAT_BC7_UNORM_SRGB);
                                          });
                    for (const auto& [compression, extension] : PackedKinds)
                    {
                        std::filesystem::path packed = path;
                        packed += extension;
                        madeCount += MakeFile(packed, compression, [&](const std::filesystem::path& output)
                                              { PackTexture(path, output, compression); });
                    }
                });
    std::println("  絵のファイルを{}個作りました", madeCount.load());
    for (const auto& [compression, extension] : PackedKinds)
    {
        std::uintmax_t size = 0;
        for (int i = 0; i < PictureCount; ++i)
        {
            size += std::filesystem::file_size(folder / std::format("{:02}.bc7{}", i, extension));
        }
        std::println("  {:<9}: 合計 {}MB", extension, size / (1024 * 1024));
    }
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
        else if (argc == 4 && argv[1] == std::wstring_view(L"pictures"))
        {
            MakePictures(argv[2], argv[3]);
        }
        else if (argc == 4 && argv[1] == std::wstring_view(L"compare"))
        {
            CompareFormats(argv[2], argv[3]);
        }
        else
        {
            std::println("使い方: Converter.exe model 入力.gltf 出力.model");
            std::println("        Converter.exe pictures 出力フォルダー texconv.exeの場所");
            std::println("        Converter.exe compare 作業フォルダー texconv.exeの場所");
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
