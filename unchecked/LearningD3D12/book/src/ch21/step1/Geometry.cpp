#include "Geometry.h"

#include <cmath>
#include <numbers>

namespace
{
// 四角形を、三角形2つにして足す。角は、外から見て左上から時計回りに渡す。
void AddQuad(std::vector<Vertex>& vertices, const std::array<Vertex, 4>& corners)
{
    for (const std::size_t index : {0, 1, 2, 0, 2, 3})
    {
        vertices.push_back(corners[index]);
    }
}
} // namespace

std::vector<Vertex> MakeCube()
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

    std::vector<Vertex> vertices;
    for (const Face& face : faces)
    {
        const Float3 right = Cross(face.normal, face.up); // 外から見た右
        const Float3 center = face.normal * 0.5f;
        const Float3 x = right * 0.5f;
        const Float3 y = face.up * 0.5f;
        AddQuad(vertices, {{
                              {center - x + y, face.normal, {0.0f, 0.0f}},
                              {center + x + y, face.normal, {1.0f, 0.0f}},
                              {center + x - y, face.normal, {1.0f, 1.0f}},
                              {center - x - y, face.normal, {0.0f, 1.0f}},
                          }});
    }
    return vertices;
}

std::vector<Vertex> MakeSphere(int slices, int stacks)
{
    constexpr float pi = std::numbers::pi_v<float>;
    const auto point = [slices, stacks](int slice, int stack)
    {
        const float u = static_cast<float>(slice) / static_cast<float>(slices);
        const float v = static_cast<float>(stack) / static_cast<float>(stacks);
        const float around = u * 2.0f * pi; // 外から見て右へ進むと、uが増える
        const float down = v * pi;           // 0が北極、πが南極
        const Float3 normal{std::sin(down) * std::cos(around), std::cos(down), std::sin(down) * std::sin(around)};
        return Vertex{normal * 0.5f, normal, {u, v}}; // 球では、中心からの向きが法線になる
    };

    std::vector<Vertex> vertices;
    for (int stack = 0; stack < stacks; ++stack)
    {
        for (int slice = 0; slice < slices; ++slice)
        {
            AddQuad(vertices, {{point(slice, stack), point(slice + 1, stack), point(slice + 1, stack + 1),
                                point(slice, stack + 1)}});
        }
    }
    return vertices;
}
