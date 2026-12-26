#include "Gltf.h"
#include "MeshOptimizer.h"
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
        Model model = LoadGltf(argv[1]);
        for (ModelPart& part : model.parts)
        {
            const float before = CacheMissesPerTriangle(part.mesh.indices, 32);
            OptimizeMesh(part.mesh);
            std::println("  三角形{}個: 1つあたりの頂点の計算 {:.2f}回 → {:.2f}回", part.mesh.indices.size() / 3, before,
                         CacheMissesPerTriangle(part.mesh.indices, 32));
        }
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
