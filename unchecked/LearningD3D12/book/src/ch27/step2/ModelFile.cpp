#include "ModelFile.h"

#include "Files.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace
{
constexpr std::uint32_t Magic = 0x4C444D44; // メモリ上で「DMDL」と並ぶ
constexpr std::uint32_t Version = 1;        // 並びを変えたら増やす。古いファイルを、間違って読まないため

struct Header
{
    std::uint32_t magic = Magic;
    std::uint32_t version = Version;
    std::uint32_t materialCount = 0;
    std::uint32_t partCount = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t vertexCount = 0; // すべての形の合計
    std::uint32_t indexCount = 0;
};

struct MaterialRecord
{
    Float4 color;
    float metallic = 0.0f;
    float roughness = 0.0f;
    std::array<char, 64> image{}; // UTF-8。余りは0で埋める
};

struct PartRecord
{
    std::uint32_t vertexCount = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t material = 0;
};

template <typename T> void Write(std::ofstream& file, std::span<const T> values)
{
    static_assert(std::is_trivially_copyable_v<T>);
    file.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size_bytes()));
}

// バイト列を、先頭から順に取り出す。
class Reader
{
public:
    explicit Reader(std::span<const std::byte> bytes) : rest_(bytes) {}

    template <typename T> std::vector<T> Take(std::size_t count)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (count > rest_.size() / sizeof(T))
        {
            throw std::runtime_error("モデルのファイルが途中で切れています");
        }
        std::vector<T> values(count);
        if (count > 0)
        {
            std::memcpy(values.data(), rest_.data(), count * sizeof(T));
        }
        rest_ = rest_.subspan(count * sizeof(T));
        return values;
    }

    bool IsEmpty() const { return rest_.empty(); }

private:
    std::span<const std::byte> rest_;
};
} // namespace

void SaveModel(const Model& model, const std::filesystem::path& path)
{
    Header header{
        .materialCount = static_cast<std::uint32_t>(model.materials.size()),
        .partCount = static_cast<std::uint32_t>(model.parts.size()),
        .instanceCount = static_cast<std::uint32_t>(model.instances.size()),
    };
    std::vector<MaterialRecord> materials;
    for (const ModelMaterial& material : model.materials)
    {
        MaterialRecord& record = materials.emplace_back(material.color, material.metallic, material.roughness);
        if (material.image.size() >= record.image.size())
        {
            throw std::runtime_error("画像のファイル名が長すぎます: " + material.image);
        }
        material.image.copy(record.image.data(), material.image.size());
    }
    std::vector<PartRecord> parts;
    for (const ModelPart& part : model.parts)
    {
        const PartRecord& record = parts.emplace_back(static_cast<std::uint32_t>(part.mesh.vertices.size()),
                                                      static_cast<std::uint32_t>(part.mesh.indices.size()),
                                                      part.material);
        header.vertexCount += record.vertexCount;
        header.indexCount += record.indexCount;
    }

    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit); // 書けなかったら、例外にする
    Write(file, std::span<const Header>(&header, 1));
    Write(file, std::span<const MaterialRecord>(materials));
    Write(file, std::span<const PartRecord>(parts));
    Write(file, std::span<const ModelInstance>(model.instances));
    for (const ModelPart& part : model.parts)
    {
        Write(file, std::span<const Vertex>(part.mesh.vertices));
    }
    for (const ModelPart& part : model.parts)
    {
        Write(file, std::span<const std::uint32_t>(part.mesh.indices));
    }
}

Model LoadModel(const std::filesystem::path& path)
{
    const std::vector<std::byte> bytes = ReadFileBytes(path);
    Reader reader(bytes);
    const Header header = reader.Take<Header>(1)[0];
    if (header.magic != Magic || header.version != Version)
    {
        throw std::runtime_error("本書のモデルではないか、形式のバージョンが違います");
    }

    Model model;
    for (const MaterialRecord& record : reader.Take<MaterialRecord>(header.materialCount))
    {
        if (record.image.back() != '\0')
        {
            throw std::runtime_error("モデルのファイルが壊れています（画像の名前）");
        }
        model.materials.push_back({record.color, record.metallic, record.roughness, record.image.data()});
    }
    const std::vector<PartRecord> parts = reader.Take<PartRecord>(header.partCount);
    model.instances = reader.Take<ModelInstance>(header.instanceCount);
    for (const PartRecord& record : parts)
    {
        model.parts.push_back({{reader.Take<Vertex>(record.vertexCount), {}}, record.material});
    }
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        model.parts[i].mesh.indices = reader.Take<std::uint32_t>(parts[i].indexCount);
    }

    // 番号の範囲を確かめる。ここを通れば、後の処理は番号を疑わなくてよい。
    bool valid = reader.IsEmpty();
    for (const ModelInstance& instance : model.instances)
    {
        valid = valid && instance.part < model.parts.size();
    }
    for (const ModelPart& part : model.parts)
    {
        valid = valid && part.material < model.materials.size() && part.mesh.indices.size() % 3 == 0;
        for (const std::uint32_t index : part.mesh.indices)
        {
            valid = valid && index < part.mesh.vertices.size();
        }
    }
    if (!valid)
    {
        throw std::runtime_error("モデルのファイルが壊れています");
    }
    return model;
}
