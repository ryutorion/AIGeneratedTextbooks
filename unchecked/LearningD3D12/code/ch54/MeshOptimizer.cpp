#include "MeshOptimizer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t CacheSize = 32; // 並べ替えで想定する、覚えておく頂点の数
constexpr std::uint32_t None = std::numeric_limits<std::uint32_t>::max();

struct VertexState
{
    std::uint32_t firstTriangle = 0; // trianglesOfVertexの中の、始まり
    std::uint32_t remaining = 0;     // まだ描いていない三角形の数
    float score = 0.0f;
};

// 頂点の点数。最近使ったものと、残りの三角形が少ないものを優先する。
float Score(std::size_t cachePosition, std::uint32_t remaining)
{
    if (remaining == 0)
    {
        return 0.0f;
    }
    float score = 0.0f;
    if (cachePosition < 3)
    {
        score = 0.75f; // 直前の三角形。続けて使うと細長い帯になるので、少し下げる
    }
    else if (cachePosition < CacheSize)
    {
        score = std::pow(1.0f - static_cast<float>(cachePosition - 3) / static_cast<float>(CacheSize - 3), 1.5f);
    }
    return score + 2.0f / std::sqrt(static_cast<float>(remaining)); // 1つだけ取り残すと、後で高くつく
}

// Tom Forsythの方法。いつも、点数の合計が最も高い三角形を次に選ぶ。
std::vector<std::uint32_t> ReorderTriangles(std::span<const std::uint32_t> indices, std::size_t vertexCount)
{
    std::vector<VertexState> vertices(vertexCount);
    for (const std::uint32_t index : indices)
    {
        ++vertices[index].remaining;
    }
    std::uint32_t offset = 0;
    for (VertexState& vertex : vertices)
    {
        vertex.firstTriangle = offset;
        offset += std::exchange(vertex.remaining, 0);
    }
    std::vector<std::uint32_t> trianglesOfVertex(indices.size()); // 頂点ごとに、使っている三角形を並べたもの
    for (std::uint32_t i = 0; i < indices.size(); ++i)
    {
        VertexState& vertex = vertices[indices[i]];
        trianglesOfVertex[vertex.firstTriangle + vertex.remaining++] = i / 3;
    }
    for (VertexState& vertex : vertices)
    {
        vertex.score = Score(CacheSize, vertex.remaining);
    }

    std::vector<std::uint32_t> result;
    result.reserve(indices.size());
    std::vector<bool> isDrawn(indices.size() / 3);
    std::vector<std::uint32_t> cache; // 先頭が、最も新しい
    std::uint32_t next = 0;           // 近くに候補がないときに、先頭から探す位置
    std::uint32_t triangle = 0;
    while (result.size() < indices.size())
    {
        if (triangle == None)
        {
            while (isDrawn[next])
            {
                ++next;
            }
            triangle = next;
        }
        isDrawn[triangle] = true;

        // 三角形を描いたことにする。3つの頂点を、キャッシュの先頭へ移す。
        std::array<std::uint32_t, 3> corners{};
        std::ranges::copy(indices.subspan(std::size_t{triangle} * 3, 3), corners.begin());
        for (const std::uint32_t corner : corners)
        {
            result.push_back(corner);
            VertexState& vertex = vertices[corner];
            const auto begin = trianglesOfVertex.begin() + vertex.firstTriangle;
            std::iter_swap(std::find(begin, begin + vertex.remaining, triangle), begin + vertex.remaining - 1);
            --vertex.remaining;
            std::erase(cache, corner);
        }
        cache.insert(cache.begin(), corners.begin(), corners.end());
        for (std::size_t position = 0; position < cache.size(); ++position) // はみ出した分も、点数を下げる
        {
            vertices[cache[position]].score = Score(position, vertices[cache[position]].remaining);
        }
        cache.resize(std::min(cache.size(), CacheSize));

        // 次は、キャッシュの頂点を使う三角形だけから選ぶ。全部を調べるより、ずっと速い。
        triangle = None;
        float best = -1.0f;
        for (const std::uint32_t index : cache)
        {
            const VertexState& vertex = vertices[index];
            for (std::uint32_t i = 0; i < vertex.remaining; ++i)
            {
                const std::uint32_t candidate = trianglesOfVertex[vertex.firstTriangle + i];
                const auto corner = indices.subspan(std::size_t{candidate} * 3, 3);
                const float score = vertices[corner[0]].score + vertices[corner[1]].score + vertices[corner[2]].score;
                if (score > best)
                {
                    best = score;
                    triangle = candidate;
                }
            }
        }
    }
    return result;
}
} // namespace

void OptimizeMesh(MeshData& mesh)
{
    mesh.indices = ReorderTriangles(mesh.indices, mesh.vertices.size());

    // 頂点も、使う順に並べ直す。近くを続けて読むので、メモリの読み取りがまとまる。使われない頂点は消える。
    std::vector<std::uint32_t> newIndex(mesh.vertices.size(), None);
    std::vector<Vertex> vertices;
    vertices.reserve(mesh.vertices.size());
    for (std::uint32_t& index : mesh.indices)
    {
        if (newIndex[index] == None)
        {
            newIndex[index] = static_cast<std::uint32_t>(vertices.size());
            vertices.push_back(mesh.vertices[index]);
        }
        index = newIndex[index];
    }
    mesh.vertices = std::move(vertices);
}

float CacheMissesPerTriangle(std::span<const std::uint32_t> indices, std::size_t cacheSize)
{
    std::vector<std::uint32_t> cache; // 入った順に並ぶ。使っても、順番は変わらない
    std::size_t misses = 0;
    for (const std::uint32_t index : indices)
    {
        if (std::ranges::find(cache, index) == cache.end())
        {
            ++misses;
            cache.push_back(index);
            if (cache.size() > cacheSize)
            {
                cache.erase(cache.begin());
            }
        }
    }
    return static_cast<float>(misses) * 3.0f / static_cast<float>(indices.size());
}
