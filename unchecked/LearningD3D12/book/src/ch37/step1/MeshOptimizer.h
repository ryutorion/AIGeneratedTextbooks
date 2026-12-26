#pragma once

#include "Geometry.h"

#include <cstddef>
#include <cstdint>
#include <span>

// 頂点シェーダーの結果を使い回しやすい順に、三角形と頂点を並べ替える。形は変わらない。
void OptimizeMesh(MeshData& mesh);

// 直前のcacheSize個を覚える仕組みで描いたときの、三角形1つあたりの頂点シェーダーの回数。0.5〜3.0になる。
float CacheMissesPerTriangle(std::span<const std::uint32_t> indices, std::size_t cacheSize);
