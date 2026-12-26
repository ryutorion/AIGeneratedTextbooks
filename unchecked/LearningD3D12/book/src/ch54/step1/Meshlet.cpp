#include "Meshlet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

namespace
{
constexpr std::uint32_t None = std::numeric_limits<std::uint32_t>::max();

// 頂点ごとの、その頂点を使う三角形の一覧。
class TriangleFinder
{
public:
    explicit TriangleFinder(const MeshData& mesh)
        : starts_(mesh.vertices.size() + 1), triangles_(mesh.indices.size())
    {
        for (const std::uint32_t vertex : mesh.indices)
        {
            ++starts_[vertex + 1];
        }
        for (std::size_t i = 1; i < starts_.size(); ++i)
        {
            starts_[i] += starts_[i - 1];
        }
        std::vector<std::uint32_t> next(starts_.begin(), starts_.end() - 1);
        for (std::size_t i = 0; i < mesh.indices.size(); ++i)
        {
            triangles_[next[mesh.indices[i]]++] = static_cast<std::uint32_t>(i / 3);
        }
    }

    std::span<const std::uint32_t> Around(std::uint32_t vertex) const
    {
        return std::span(triangles_).subspan(starts_[vertex], starts_[vertex + 1] - starts_[vertex]);
    }

private:
    std::vector<std::uint32_t> starts_;
    std::vector<std::uint32_t> triangles_;
};

// 囲む球と、向きの範囲を求める。
void SetBounds(Meshlet& meshlet, const MeshData& mesh, std::span<const std::uint32_t> vertices,
               std::span<const std::uint32_t> triangles)
{
    const auto position = [&](std::uint32_t local) { return mesh.vertices[vertices[local]].position; };
    Float3 low = position(0);
    Float3 high = low;
    for (std::uint32_t i = 1; i < vertices.size(); ++i)
    {
        const Float3 p = position(i);
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    meshlet.center = (low + high) * 0.5f;
    for (std::uint32_t i = 0; i < vertices.size(); ++i)
    {
        meshlet.radius = std::max(meshlet.radius, Length(position(i) - meshlet.center));
    }

    // 三角形の表の向き。頂点の法線ではなく、面そのものから求める。
    std::vector<Float3> normals;
    Float3 sum{};
    for (const std::uint32_t triangle : triangles)
    {
        const Float3 a = position(triangle & 0xff);
        const Float3 normal = Cross(position(triangle >> 8 & 0xff) - a, position(triangle >> 16) - a);
        if (Length(normal) > 0.0f) // つぶれた三角形は描かれないので、向きに数えない
        {
            normals.push_back(Normalize(normal));
            sum = sum + normals.back();
        }
    }
    if (normals.empty() || Length(sum) < 1.0e-6f)
    {
        return; // 向きがそろっていない。cutoffは1のまま
    }
    meshlet.axis = Normalize(sum);
    float narrowest = 1.0f; // 軸からいちばん離れた向きの、余弦
    for (const Float3& normal : normals)
    {
        narrowest = std::min(narrowest, Dot(normal, meshlet.axis));
    }
    if (narrowest > 0.0f)
    {
        meshlet.cutoff = std::sqrt(1.0f - narrowest * narrowest);
    }
}
} // namespace

MeshletData BuildMeshlets(const MeshData& mesh)
{
    MeshletData data;
    const TriangleFinder finder(mesh);
    const std::size_t triangleCount = mesh.indices.size() / 3;
    std::vector<bool> used(triangleCount);
    std::vector<std::uint32_t> locals(mesh.vertices.size(), None); // 今のメッシュレットの中での番号
    std::vector<std::uint32_t> candidates;                         // 今のメッシュレットの隣にある三角形

    const auto corners = [&](std::uint32_t triangle)
    { return std::span(mesh.indices).subspan(std::size_t{triangle} * 3, 3); };
    const auto newVertices = [&](std::uint32_t triangle)
    { return std::ranges::count_if(corners(triangle), [&](std::uint32_t vertex) { return locals[vertex] == None; }); };

    // まだ入れていない三角形のうち、番号がいちばん若い物。
    std::uint32_t next = 0;
    const auto skipUsed = [&]
    {
        while (next < triangleCount && used[next])
        {
            ++next;
        }
        return next < triangleCount;
    };
    while (skipUsed())
    {
        Meshlet meshlet{
            .firstVertex = static_cast<std::uint32_t>(data.vertices.size()),
            .firstTriangle = static_cast<std::uint32_t>(data.triangles.size()),
        };
        Float3 sum{}; // 入れた頂点の、位置の合計
        candidates.clear();
        while (meshlet.triangleCount < MeshletData::MaxTriangles && skipUsed())
        {
            if (candidates.empty())
            {
                candidates.push_back(next); // つながった三角形がない。離れた物でも、詰める
            }
            // 新しい頂点が少ない物を選ぶ。同じなら、真ん中に近い物。丸くまとまる。
            const Float3 middle = sum * (1.0f / static_cast<float>(std::max(meshlet.vertexCount, 1u)));
            std::uint32_t best = None;
            std::pair<std::ptrdiff_t, float> bestCost{4, 0.0f};
            for (const std::uint32_t triangle : candidates)
            {
                const auto c = corners(triangle);
                const Float3 center = (mesh.vertices[c[0]].position + mesh.vertices[c[1]].position +
                                       mesh.vertices[c[2]].position) * (1.0f / 3.0f);
                const std::pair cost{newVertices(triangle), Length(center - middle)};
                if (cost < bestCost)
                {
                    bestCost = cost;
                    best = triangle;
                }
            }
            if (meshlet.vertexCount + bestCost.first > MeshletData::MaxVertices)
            {
                break;
            }

            std::uint32_t packed = 0;
            const auto c = corners(best);
            for (std::uint32_t i = 0; i < 3; ++i)
            {
                if (locals[c[i]] == None)
                {
                    locals[c[i]] = meshlet.vertexCount++;
                    data.vertices.push_back(c[i]);
                    sum = sum + mesh.vertices[c[i]].position;
                }
                packed |= locals[c[i]] << (8 * i);
            }
            data.triangles.push_back(packed);
            ++meshlet.triangleCount;
            used[best] = true;
            std::erase(candidates, best);
            for (const std::uint32_t vertex : c)
            {
                for (const std::uint32_t triangle : finder.Around(vertex))
                {
                    if (!used[triangle] && !std::ranges::contains(candidates, triangle))
                    {
                        candidates.push_back(triangle);
                    }
                }
            }
        }

        const auto vertices = std::span(data.vertices).subspan(meshlet.firstVertex);
        SetBounds(meshlet, mesh, vertices, std::span(data.triangles).subspan(meshlet.firstTriangle));
        for (const std::uint32_t vertex : vertices)
        {
            locals[vertex] = None;
        }
        data.meshlets.push_back(meshlet);
    }
    return data;
}
