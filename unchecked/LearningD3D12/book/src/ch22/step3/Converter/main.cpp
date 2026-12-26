#include "Gltf.h"
#include "ModelFile.h"

#include <cstdlib>
#include <exception>
#include <print>

// glTFを、本書の独自形式に変換する。ビルドの途中で、自動的に呼ばれる。
int wmain(int argc, wchar_t* argv[])
{
    if (argc != 3)
    {
        std::println("使い方: Converter.exe 入力.gltf 出力.model");
        return EXIT_FAILURE;
    }
    try
    {
        const Model model = LoadGltf(argv[1]);
        SaveModel(model, argv[2]);
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        // 「error 番号:」の形で書くと、Visual Studioのエラー一覧に載る。
        std::println("Converter : error CV0001: {}", error.what());
        return EXIT_FAILURE;
    }
}
