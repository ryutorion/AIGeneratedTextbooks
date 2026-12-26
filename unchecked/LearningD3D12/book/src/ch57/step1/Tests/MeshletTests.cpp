#include "Meshlet.h"

#include <CppUnitTest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
// 三角形を、元の頂点の番号に戻す。回して、いちばん小さい番号を先頭にする。
std::array<std::uint32_t, 3> Canonical(std::uint32_t a, std::uint32_t b, std::uint32_t c)
{
    std::array<std::uint32_t, 3> triangle{a, b, c};
    std::ranges::rotate(triangle, std::ranges::min_element(triangle));
    return triangle;
}
} // namespace

TEST_CLASS(MeshletTests)
{
public:
    TEST_METHOD(KeepsEveryTriangleOnce)
    {
        const MeshData mesh = MakeSphere();
        const MeshletData data = BuildMeshlets(mesh);
        std::vector<std::array<std::uint32_t, 3>> before;
        std::vector<std::array<std::uint32_t, 3>> after;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3)
        {
            before.push_back(Canonical(mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]));
        }
        for (const Meshlet& meshlet : data.meshlets)
        {
            for (std::uint32_t i = 0; i < meshlet.triangleCount; ++i)
            {
                const std::uint32_t packed = data.triangles[meshlet.firstTriangle + i];
                const auto vertex = [&](int shift)
                { return data.vertices[meshlet.firstVertex + (packed >> shift & 0xff)]; };
                after.push_back(Canonical(vertex(0), vertex(8), vertex(16)));
            }
        }
        std::ranges::sort(before);
        std::ranges::sort(after);
        Assert::IsTrue(before == after); // 裏返ってもいない
    }

    TEST_METHOD(StaysWithinLimits)
    {
        const MeshletData data = BuildMeshlets(MakeSphere(64, 32));
        for (const Meshlet& meshlet : data.meshlets)
        {
            Assert::IsTrue(meshlet.vertexCount <= MeshletData::MaxVertices);
            Assert::IsTrue(meshlet.triangleCount <= MeshletData::MaxTriangles && meshlet.triangleCount > 0);
        }
    }

    TEST_METHOD(SphereCoversVertices)
    {
        const MeshData mesh = MakeSphere();
        const MeshletData data = BuildMeshlets(mesh);
        for (const Meshlet& meshlet : data.meshlets)
        {
            for (std::uint32_t i = 0; i < meshlet.vertexCount; ++i)
            {
                const Float3 position = mesh.vertices[data.vertices[meshlet.firstVertex + i]].position;
                Assert::IsTrue(Length(position - meshlet.center) <= meshlet.radius * 1.0001f);
            }
        }
    }

    TEST_METHOD(CubeIsNeverCulledByDirection)
    {
        // 6つの面が全部入るので、どこから見ても、どれかが表を向く。
        const MeshletData data = BuildMeshlets(MakeCube());
        Assert::AreEqual(std::size_t{1}, data.meshlets.size());
        Assert::AreEqual(1.0f, data.meshlets[0].cutoff);
    }

    TEST_METHOD(ConeHidesOnlyBackFaces)
    {
        const MeshData mesh = MakeSphere(64, 32);
        const MeshletData data = BuildMeshlets(mesh);
        int culled = 0;
        for (int i = 0; i < 32; ++i)
        {
            const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / 16.0f;
            const Float3 eye{2.0f * std::cos(angle), 0.7f, 2.0f * std::sin(angle)};
            for (const Meshlet& meshlet : data.meshlets)
            {
                const Float3 toCenter = meshlet.center - eye;
                if (Dot(toCenter, meshlet.axis) < meshlet.cutoff * Length(toCenter) + meshlet.radius)
                {
                    continue;
                }
                ++culled;
                for (std::uint32_t t = 0; t < meshlet.triangleCount; ++t)
                {
                    const std::uint32_t packed = data.triangles[meshlet.firstTriangle + t];
                    const auto position = [&](int shift)
                    { return mesh.vertices[data.vertices[meshlet.firstVertex + (packed >> shift & 0xff)]].position; };
                    const Float3 a = position(0);
                    const Float3 normal = Cross(position(8) - a, position(16) - a);
                    Assert::IsTrue(Dot(a - eye, normal) >= -1.0e-6f); // 省いた物は、すべて裏向き
                }
            }
        }
        Assert::IsTrue(culled > 0);
    }
};
