#pragma once

#include "LinearMath.h"

#include <array>
#include <vector>

// 頂点バッファーに並べる、1頂点分の値。
struct Vertex
{
    Float3 position;
    Float3 normal;           // 面の外向き。長さは1
    std::array<float, 2> uv; // 画像のどこを貼るか。左上が(0, 0)、右下が(1, 1)
};

// どちらも、3つの頂点ごとに三角形1つ。外から見て時計回り。
std::vector<Vertex> MakeCube();                                // 1辺が1
std::vector<Vertex> MakeSphere(int slices = 32, int stacks = 16); // 直径が1。slicesは横、stacksは縦の分割
