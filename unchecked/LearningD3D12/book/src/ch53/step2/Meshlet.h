#pragma once

#include "Geometry.h"

#include <cstdint>
#include <vector>

// 1つのメッシュレット。HLSLのMeshletと、同じ順に並べる。
struct Meshlet
{
    std::uint32_t firstVertex = 0;   // MeshletData::verticesの何番目からか
    std::uint32_t vertexCount = 0;
    std::uint32_t firstTriangle = 0; // MeshletData::trianglesの何番目からか
    std::uint32_t triangleCount = 0;
    Float3 center; // 全体を囲む球。モデルの座標
    float radius = 0.0f;
    Float3 axis;   // 三角形の向きの、平均
    float cutoff = 1.0f; // この値より大きく向こうを向いたら、全部が裏。1なら、決して省かない
};

// メッシュレットに分けた形。
struct MeshletData
{
    static constexpr std::uint32_t MaxVertices = 64;
    static constexpr std::uint32_t MaxTriangles = 126;

    std::vector<Meshlet> meshlets;
    std::vector<std::uint32_t> vertices;  // 元の頂点の番号
    std::vector<std::uint32_t> triangles; // 1つの三角形。8ビットずつ、メッシュレットの中での頂点の番号が3つ
};

MeshletData BuildMeshlets(const MeshData& mesh);
