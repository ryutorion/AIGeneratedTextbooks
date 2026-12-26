#include "Geometry.h"

#include <cmath>
#include <numbers>

namespace
{
// 四角形を、三角形2つにして足す。角の番号は、外から見て左上から時計回りに渡す。
void AddQuad(std::vector<std::uint32_t>& indices, const std::array<std::uint32_t, 4>& corners)
{
    for (const std::size_t corner : {0, 1, 2, 0, 2, 3})
    {
        indices.push_back(corners[corner]);
    }
}
} // namespace

MeshData MakeCube()
{
    // 面の外向きの向きと、その面を外から見たときの上。
    struct Face
    {
        Float3 normal;
        Float3 up;
    };
    constexpr std::array<Face, 6> faces{{
        {{1, 0, 0}, {0, 1, 0}},
        {{-1, 0, 0}, {0, 1, 0}},
        {{0, 1, 0}, {0, 0, 1}},
        {{0, -1, 0}, {0, 0, 1}},
        {{0, 0, 1}, {0, 1, 0}},
        {{0, 0, -1}, {0, 1, 0}},
    }};

    MeshData mesh;
    for (const Face& face : faces)
    {
        const Float3 right = Cross(face.normal, face.up); // 外から見た右
        const Float3 center = face.normal * 0.5f;
        const Float3 x = right * 0.5f;
        const Float3 y = face.up * 0.5f;
        const std::uint32_t first = static_cast<std::uint32_t>(mesh.vertices.size());
        // 角の位置は隣の面と同じでも、法線が違うので、面ごとに4つ要る。
        mesh.vertices.push_back({center - x + y, face.normal, {0.0f, 0.0f}});
        mesh.vertices.push_back({center + x + y, face.normal, {1.0f, 0.0f}});
        mesh.vertices.push_back({center + x - y, face.normal, {1.0f, 1.0f}});
        mesh.vertices.push_back({center - x - y, face.normal, {0.0f, 1.0f}});
        AddQuad(mesh.indices, {first, first + 1, first + 2, first + 3});
    }
    return mesh;
}

MeshData MakeSphere(int slices, int stacks)
{
    constexpr float pi = std::numbers::pi_v<float>;
    MeshData mesh;
    for (int stack = 0; stack <= stacks; ++stack)
    {
        for (int slice = 0; slice <= slices; ++slice) // 1周した継ぎ目は、uが0と1で違うので、2つ要る
        {
            const float u = static_cast<float>(slice) / static_cast<float>(slices);
            const float v = static_cast<float>(stack) / static_cast<float>(stacks);
            const float around = u * 2.0f * pi; // 外から見て右へ進むと、uが増える
            const float down = v * pi;          // 0が北極、πが南極
            const Float3 normal{std::sin(down) * std::cos(around), std::cos(down), std::sin(down) * std::sin(around)};
            mesh.vertices.push_back({normal * 0.5f, normal, {u, v}}); // 球では、中心からの向きが法線になる
        }
    }

    const std::uint32_t row = static_cast<std::uint32_t>(slices) + 1; // 横1列の頂点の数
    for (std::uint32_t stack = 0; stack < static_cast<std::uint32_t>(stacks); ++stack)
    {
        for (std::uint32_t slice = 0; slice < static_cast<std::uint32_t>(slices); ++slice)
        {
            const std::uint32_t corner = stack * row + slice;
            AddQuad(mesh.indices, {corner, corner + 1, corner + row + 1, corner + row});
        }
    }
    return mesh;
}
