#include "Geometry.h"
#include "MeshOptimizer.h"

#include <CppUnitTest.h>

#include <algorithm>
#include <array>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
// 三角形ごとの頂点の位置を、並び順に左右されない形で集める。
std::vector<std::array<float, 9>> Triangles(const MeshData& mesh)
{
    std::vector<std::array<float, 9>> triangles;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
    {
        const Float3 a = mesh.vertices[mesh.indices[i]].position;
        const Float3 b = mesh.vertices[mesh.indices[i + 1]].position;
        const Float3 c = mesh.vertices[mesh.indices[i + 2]].position;
        triangles.push_back({a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z});
    }
    std::ranges::sort(triangles);
    return triangles;
}
} // namespace

TEST_CLASS(MeshOptimizerTests)
{
public:
    TEST_METHOD(KeepsEveryTriangle)
    {
        const MeshData original = MakeSphere(24, 12);
        MeshData optimized = original;
        OptimizeMesh(optimized);
        Assert::IsTrue(Triangles(original) == Triangles(optimized));
    }

    TEST_METHOD(FacesPointOutward)
    {
        for (const MeshData& mesh : {MakeCube(), MakeSphere(8, 4)})
        {
            for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
            {
                const Float3 a = mesh.vertices[mesh.indices[i]].position;
                const Float3 b = mesh.vertices[mesh.indices[i + 1]].position;
                const Float3 c = mesh.vertices[mesh.indices[i + 2]].position;
                Assert::IsTrue(Dot(Cross(b - a, c - a), a + b + c) >= -1e-6f); // 中心から離れる向き
            }
        }
    }

    TEST_METHOD(ReducesCacheMisses)
    {
        MeshData mesh = MakeSphere(100, 50); // 1列が32より長いと、前の列を忘れてしまう
        const float before = CacheMissesPerTriangle(mesh.indices, 32);
        OptimizeMesh(mesh);
        const float after = CacheMissesPerTriangle(mesh.indices, 32);
        Assert::IsTrue(before > 0.95f);
        Assert::IsTrue(after < 0.75f);
    }

    TEST_METHOD(CountsMisses)
    {
        // 辺を共有する2つの三角形。6回の参照のうち、初めてなのは4つ。
        const std::array<std::uint32_t, 6> indices{0, 1, 2, 2, 1, 3};
        Assert::AreEqual(2.0f, CacheMissesPerTriangle(indices, 32));
    }
};
