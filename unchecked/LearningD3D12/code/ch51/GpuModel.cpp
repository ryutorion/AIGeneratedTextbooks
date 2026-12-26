#include "GpuModel.h"

#include "Image.h"

#include <filesystem>
#include <map>
#include <string>

namespace
{
ObjectConstants ToConstants(const ModelMaterial& material, UINT texture, UINT mesh)
{
    return {.color = material.color,
            .metallic = material.metallic,
            .roughness = material.roughness,
            .texture = texture,
            .mesh = mesh};
}
} // namespace

GpuModel::GpuModel(GeometryPool& geometry, const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                   DescriptorHeap& descriptors, const MipGenerator& mips, const Model& model)
    : instances_(model.instances)
{
    // 同じ画像は、1回だけ読む。
    std::map<std::string, UINT> indices;
    const auto index = [&](const std::string& name)
    {
        const auto [found, isNew] = indices.try_emplace(name);
        if (isNew)
        {
            const std::wstring wide = std::filesystem::path(std::u8string(name.begin(), name.end())).native();
            const Texture& texture = textures_.emplace_back(device, memory, queue, commands, descriptors, mips,
                                                            name.empty() ? WhiteImage() : LoadImageFile(wide),
                                                            name.empty() ? L"White Texture" : wide.c_str());
            found->second = texture.Index();
        }
        return found->second;
    };

    for (const ModelPart& part : model.parts)
    {
        const ModelMaterial& material = model.materials[part.material];
        parts_.push_back(ToConstants(material, index(material.image), geometry.Add(part.mesh)));
    }
}

void GpuModel::AddTo(ObjectList& objects, const Float4x4& world) const
{
    for (const ModelInstance& instance : instances_)
    {
        ObjectConstants object = parts_[instance.part];
        object.world = instance.world * world;
        objects.Add(object);
    }
}
