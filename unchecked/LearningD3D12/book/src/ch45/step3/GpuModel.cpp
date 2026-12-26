#include "GpuModel.h"

#include "Image.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>

namespace
{
ObjectConstants ToConstants(const ModelMaterial& material)
{
    return {.color = material.color, .metallic = material.metallic, .roughness = material.roughness};
}
} // namespace

GpuModel::GpuModel(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                   DescriptorHeap& descriptors, const MipGenerator& mips, const Model& model)
    : instances_(model.instances)
{
    // 同じ画像は、1回だけ読む。
    std::map<std::string, D3D12_GPU_DESCRIPTOR_HANDLE> views;
    const auto view = [&](const std::string& name)
    {
        const auto [found, isNew] = views.try_emplace(name);
        if (isNew)
        {
            const std::wstring wide = std::filesystem::path(std::u8string(name.begin(), name.end())).native();
            const Texture& texture = textures_.emplace_back(device, memory, queue, commands, descriptors, mips,
                                                            name.empty() ? WhiteImage() : LoadImageFile(wide),
                                                            name.empty() ? L"White Texture" : wide.c_str());
            found->second = texture.View();
        }
        return found->second;
    };

    for (std::size_t i = 0; i < model.parts.size(); ++i)
    {
        const ModelPart& part = model.parts[i];
        const ModelMaterial& material = model.materials[part.material];
        parts_.push_back({
            .mesh = Mesh(device, memory, queue, commands, part.mesh, (L"Model Part " + std::to_wstring(i)).c_str()),
            .material = {.constants = ToConstants(material), .texture = view(material.image)},
        });
    }
}

void GpuModel::AddTo(RenderQueue& queue, const Float4x4& world) const
{
    for (const ModelInstance& instance : instances_)
    {
        const Part& part = parts_[instance.part];
        ObjectConstants constants = part.material.constants;
        constants.world = instance.world * world;
        queue.Add(part.mesh, part.material.texture, constants);
    }
}
