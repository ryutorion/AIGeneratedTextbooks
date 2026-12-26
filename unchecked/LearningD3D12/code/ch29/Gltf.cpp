#include "Gltf.h"

#include "Files.h"
#include "Json.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
// componentTypeの値。OpenGLの定数がそのまま使われている。
enum class Component
{
    UInt8 = 5121,
    UInt16 = 5123,
    UInt32 = 5125,
    Float = 5126,
};

std::size_t SizeOf(Component component)
{
    switch (component)
    {
    case Component::UInt8: return 1;
    case Component::UInt16: return 2;
    case Component::UInt32:
    case Component::Float: return 4;
    }
    throw std::runtime_error("glTF: 対応していないcomponentTypeです");
}

std::string_view AsText(const std::vector<std::byte>& bytes)
{
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

std::filesystem::path FromUtf8(std::string_view text)
{
    return std::u8string(text.begin(), text.end());
}

std::size_t IndexOr(const Json& object, std::string_view key, std::size_t fallback)
{
    const Json* const found = object.Find(key);
    return found ? found->Index() : fallback;
}

float NumberOr(const Json& object, std::string_view key, float fallback)
{
    const Json* const found = object.Find(key);
    return found ? static_cast<float>(found->Number()) : fallback;
}

// 数値がN個並んだ配列。なければfallback。
template <std::size_t N>
std::array<float, N> NumbersOr(const Json& object, std::string_view key, const std::array<float, N>& fallback)
{
    const Json* const found = object.Find(key);
    if (!found)
    {
        return fallback;
    }
    if (found->Items().size() != N)
    {
        throw std::runtime_error(std::format("glTF: 「{}」の値の数が違います", key));
    }
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = static_cast<float>((*found)[i].Number());
    }
    return result;
}

// 右手系と左手系を行き来する。z軸の向きの約束が変わるだけで、物の見た目は変わらない。
Float3 FlipZ(const std::array<float, 3>& v)
{
    return {v[0], v[1], -v[2]};
}

Float4x4 FlipZ(const Float4x4& matrix)
{
    const Float4x4 mirror = Scaling({1.0f, 1.0f, -1.0f});
    return mirror * matrix * mirror; // 右手系へ戻し、元の変換をして、また左手系にする
}

class Loader
{
public:
    explicit Loader(const std::filesystem::path& path) : json_(Json::Parse(AsText(ReadFileBytes(path))))
    {
        if (!json_["asset"]["version"].String().starts_with("2."))
        {
            throw std::runtime_error("glTF: バージョン2ではありません");
        }
        if (const Json* const required = json_.Find("extensionsRequired"); required && !required->Items().empty())
        {
            throw std::runtime_error("glTF: 対応していない拡張が必要です: " + (*required)[0].String());
        }
        for (const Json& buffer : json_["buffers"].Items())
        {
            const Json* const uri = buffer.Find("uri");
            if (!uri || uri->String().starts_with("data:"))
            {
                throw std::runtime_error("glTF: データは、別の.binファイルに置いてください");
            }
            buffers_.push_back(ReadFileBytes(path.parent_path() / FromUtf8(uri->String())));
        }
    }

    Model Load()
    {
        LoadMaterials();
        LoadParts();
        const Json& scene = json_["scenes"][IndexOr(json_, "scene", 0)];
        for (const Json& node : scene["nodes"].Items())
        {
            AddNode(node.Index(), Identity(), 0);
        }
        return std::move(model_);
    }

private:
    // アクセサーは「何の型の値が、何個、どこから並ぶか」。1個分のバイト列を、順に渡す。
    template <typename Function>
    std::size_t ForEachElement(std::size_t accessorIndex, std::string_view type, std::size_t componentCount,
                               Function&& function) const
    {
        const Json& accessor = json_["accessors"][accessorIndex];
        if (accessor["type"].String() != type || accessor.Find("sparse") || !accessor.Find("bufferView"))
        {
            throw std::runtime_error(std::format("glTF: アクセサー{}の形式には対応していません", accessorIndex));
        }
        const auto component = static_cast<Component>(accessor["componentType"].Index());
        const std::size_t elementSize = SizeOf(component) * componentCount;

        const Json& view = json_["bufferViews"][accessor["bufferView"].Index()];
        const std::size_t stride = IndexOr(view, "byteStride", elementSize); // 省略されていたら、隙間なし
        const std::size_t offset = IndexOr(view, "byteOffset", 0) + IndexOr(accessor, "byteOffset", 0);
        const std::size_t count = accessor["count"].Index();

        // ファイルの数値は信用しない。最後の1個まで、データの中に収まることを確かめる。
        const std::size_t bufferIndex = view["buffer"].Index();
        const std::size_t size = bufferIndex < buffers_.size() ? buffers_[bufferIndex].size() : 0;
        if (count == 0 || stride < elementSize || offset > size || size - offset < elementSize ||
            (size - offset - elementSize) / stride < count - 1)
        {
            throw std::runtime_error(std::format("glTF: アクセサー{}が、データの外を指しています", accessorIndex));
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            function(i, component, buffers_[bufferIndex].data() + offset + i * stride);
        }
        return count;
    }

    // 浮動小数点の値がN個で1組のアクセサー。
    template <std::size_t N>
    std::vector<std::array<float, N>> ReadFloats(std::size_t accessorIndex, std::string_view type) const
    {
        std::vector<std::array<float, N>> result;
        ForEachElement(accessorIndex, type, N,
                       [&](std::size_t, Component component, const std::byte* bytes)
                       {
                           if (component != Component::Float)
                           {
                               throw std::runtime_error("glTF: 頂点の値は、浮動小数点だけに対応しています");
                           }
                           std::memcpy(result.emplace_back().data(), bytes, sizeof(float) * N);
                       });
        return result;
    }

    std::vector<std::uint32_t> ReadIndices(std::size_t accessorIndex, std::size_t vertexCount) const
    {
        std::vector<std::uint32_t> result;
        ForEachElement(accessorIndex, "SCALAR", 1,
                       [&](std::size_t, Component component, const std::byte* bytes)
                       {
                           std::uint32_t index = 0;
                           if (component == Component::Float)
                           {
                               throw std::runtime_error("glTF: インデックスが整数ではありません");
                           }
                           std::memcpy(&index, bytes, SizeOf(component)); // 下位のバイトが先なので、そのまま広がる
                           if (index >= vertexCount)
                           {
                               throw std::runtime_error("glTF: インデックスが、頂点の数を超えています");
                           }
                           result.push_back(index);
                       });
        return result;
    }

    void LoadMaterials()
    {
        const Json* const materials = json_.Find("materials");
        for (std::size_t i = 0; materials && i < materials->Items().size(); ++i)
        {
            ModelMaterial& result = model_.materials.emplace_back();
            result.metallic = 1.0f; // 省略されたときの値は、仕様で決まっている
            const Json* const pbr = (*materials)[i].Find("pbrMetallicRoughness");
            if (!pbr)
            {
                continue;
            }
            const auto color = NumbersOr<4>(*pbr, "baseColorFactor", {1.0f, 1.0f, 1.0f, 1.0f});
            result.color = {color[0], color[1], color[2], color[3]};
            result.metallic = NumberOr(*pbr, "metallicFactor", 1.0f);
            result.roughness = NumberOr(*pbr, "roughnessFactor", 1.0f);
            if (const Json* const texture = pbr->Find("baseColorTexture"))
            {
                const Json& source = json_["textures"][(*texture)["index"].Index()]["source"];
                result.image = json_["images"][source.Index()]["uri"].String();
            }
        }
        model_.materials.emplace_back(); // 材質の指定がない形のための、予備
    }

    void LoadParts()
    {
        for (const Json& mesh : json_["meshes"].Items())
        {
            const std::size_t first = model_.parts.size();
            for (const Json& primitive : mesh["primitives"].Items())
            {
                if (IndexOr(primitive, "mode", 4) != 4)
                {
                    throw std::runtime_error("glTF: 三角形のリスト以外には対応していません");
                }
                const Json& attributes = primitive["attributes"];
                const auto positions = ReadFloats<3>(attributes["POSITION"].Index(), "VEC3");
                const auto normals = ReadFloats<3>(attributes["NORMAL"].Index(), "VEC3");
                std::vector<std::array<float, 2>> uvs(positions.size());
                if (const Json* const uv = attributes.Find("TEXCOORD_0"))
                {
                    uvs = ReadFloats<2>(uv->Index(), "VEC2");
                }
                if (normals.size() != positions.size() || uvs.size() != positions.size())
                {
                    throw std::runtime_error("glTF: 頂点の値の個数がそろっていません");
                }

                ModelPart& part = model_.parts.emplace_back();
                part.material = static_cast<std::uint32_t>(
                    IndexOr(primitive, "material", model_.materials.size() - 1));
                if (part.material >= model_.materials.size())
                {
                    throw std::runtime_error("glTF: 材質の番号が範囲の外です");
                }
                for (std::size_t i = 0; i < positions.size(); ++i)
                {
                    part.mesh.vertices.push_back({FlipZ(positions[i]), FlipZ(normals[i]), uvs[i]});
                }
                part.mesh.indices = ReadIndices(primitive["indices"].Index(), positions.size());
                if (part.mesh.indices.size() % 3 != 0)
                {
                    throw std::runtime_error("glTF: インデックスの数が、3の倍数ではありません");
                }
                // glTFの面は、外から見て反時計回り。Direct3Dの標準に合わせ、2つを入れ替えて時計回りにする。
                for (std::size_t i = 0; i < part.mesh.indices.size(); i += 3)
                {
                    std::swap(part.mesh.indices[i + 1], part.mesh.indices[i + 2]);
                }
            }
            partsOfMesh_.emplace_back(first, model_.parts.size());
        }
    }

    // ノードの変換。glTFは列ベクトルを列優先で並べるので、本書の行ベクトルを行優先で並べたものと、同じ並びになる。
    static Float4x4 LocalTransform(const Json& node)
    {
        if (node.Find("matrix"))
        {
            const auto values = NumbersOr<16>(node, "matrix", {});
            Float4x4 matrix;
            std::memcpy(&matrix, values.data(), sizeof(matrix));
            return FlipZ(matrix);
        }
        const auto s = NumbersOr<3>(node, "scale", {1.0f, 1.0f, 1.0f});
        const auto r = NumbersOr<4>(node, "rotation", {0.0f, 0.0f, 0.0f, 1.0f});
        const auto t = NumbersOr<3>(node, "translation", {0.0f, 0.0f, 0.0f});
        return FlipZ(Scaling({s[0], s[1], s[2]}) * RotationQuaternion({r[0], r[1], r[2], r[3]}) *
                     Translation({t[0], t[1], t[2]}));
    }

    void AddNode(std::size_t index, const Float4x4& parent, int depth)
    {
        if (depth > 64)
        {
            throw std::runtime_error("glTF: ノードの階層が深すぎるか、循環しています");
        }
        const Json& node = json_["nodes"][index];
        const Float4x4 world = LocalTransform(node) * parent; // 自分の変換の後で、親の変換をする
        if (const Json* const mesh = node.Find("mesh"))
        {
            const auto [begin, end] = partsOfMesh_.at(mesh->Index());
            for (std::size_t part = begin; part < end; ++part)
            {
                model_.instances.push_back({static_cast<std::uint32_t>(part), world});
            }
        }
        if (const Json* const children = node.Find("children"))
        {
            for (const Json& child : children->Items())
            {
                AddNode(child.Index(), world, depth + 1);
            }
        }
    }

    Json json_;
    std::vector<std::vector<std::byte>> buffers_;
    std::vector<std::pair<std::size_t, std::size_t>> partsOfMesh_; // メッシュごとの、partsの範囲
    Model model_;
};
} // namespace

Model LoadGltf(const std::filesystem::path& path)
{
    return Loader(path).Load();
}
