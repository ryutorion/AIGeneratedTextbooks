#include "Gltf.h"

#include <CppUnitTest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
constexpr float Tolerance = 1e-5f;

// z = 1の平面にあり、+z側（glTFの正面）を向いた三角形。位置、法線、番号の順に並べる。
constexpr std::array<float, 18> Vertices{0, 0, 1, 1, 0, 1, 0, 1, 1, /**/ 0, 0, 1, 0, 0, 1, 0, 0, 1};
constexpr std::array<unsigned short, 3> Indices{0, 1, 2};

Model LoadTriangle(const std::string& indexCount)
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "LearningD3D12Tests";
    std::filesystem::create_directories(folder);
    std::ofstream binary(folder / "triangle.bin", std::ios::binary);
    binary.write(reinterpret_cast<const char*>(Vertices.data()), sizeof(Vertices));
    binary.write(reinterpret_cast<const char*>(Indices.data()), sizeof(Indices));
    binary.close();

    std::ofstream(folder / "triangle.gltf") << R"({
        "asset": {"version": "2.0"}, "scenes": [{"nodes": [0]}],
        "nodes": [{"translation": [0, 0, 10], "children": [1]}, {"mesh": 0, "scale": [2, 2, 2]}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 2}]}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 0, "byteOffset": 36, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 1, "componentType": 5123, "count": )" + indexCount + R"(, "type": "SCALAR"}],
        "bufferViews": [{"buffer": 0, "byteLength": 72}, {"buffer": 0, "byteOffset": 72, "byteLength": 6}],
        "buffers": [{"uri": "triangle.bin", "byteLength": 78}]})";
    return LoadGltf(folder / "triangle.gltf");
}
} // namespace

TEST_CLASS(GltfTests)
{
public:
    TEST_METHOD(ConvertsToLeftHanded)
    {
        const Model model = LoadTriangle("3");
        const MeshData& mesh = model.parts.at(0).mesh;
        Assert::IsTrue(mesh.vertices[1].position == Float3{1, 0, -1});
        Assert::IsTrue(mesh.vertices[1].normal == Float3{0, 0, -1});

        // 時計回りなら、2辺の外積が、法線と同じ側を向く。
        const Float3 a = mesh.vertices[mesh.indices[0]].position;
        const Float3 b = mesh.vertices[mesh.indices[1]].position;
        const Float3 c = mesh.vertices[mesh.indices[2]].position;
        Assert::IsTrue(Dot(Cross(b - a, c - a), mesh.vertices[0].normal) > 0.0f);
    }

    TEST_METHOD(CombinesParentTransform)
    {
        const Model model = LoadTriangle("3");
        const Float3 world = TransformPoint({1, 0, -1}, model.instances.at(0).world); // 2倍してから、奥へ動かす
        Assert::AreEqual(2.0f, world.x, Tolerance);
        Assert::AreEqual(-12.0f, world.z, Tolerance);
    }

    TEST_METHOD(RejectsIndicesOutsideFile)
    {
        Assert::ExpectException<std::runtime_error>([] { LoadTriangle("6"); });
    }
};
