#pragma once

#include "LinearMath.h"

#include <array>
#include <cstdint>
#include <vector>

// 頂点バッファーに並べる、1頂点分の値。
struct Vertex
{
    Float3 position;
    Float3 normal;           // 面の外向き。長さは1
    std::array<float, 2> uv; // 画像のどこを貼るか。左上が(0, 0)、右下が(1, 1)
};

// 形を表すデータ。3つの番号ごとに三角形1つで、外から見て時計回り。
struct MeshData
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // verticesの何番目か
};

MeshData MakeCube();                                // 1辺が1
MeshData MakeSphere(int slices = 32, int stacks = 16); // 直径が1。slicesは横、stacksは縦の分割
