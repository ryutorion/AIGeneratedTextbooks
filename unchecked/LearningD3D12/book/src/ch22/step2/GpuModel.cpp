#include "GpuModel.h"

#include "Image.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>

namespace
{
// 画像がない材質のための、1×1の白。掛けても色が変わらない。
Image WhiteImage()
{
    return {.width = 1, .height = 1, .pixels = std::vector(Image::BytesPerPixel, std::byte{0xFF})};
}

ObjectConstants ToConstants(const ModelMaterial& material)
{
    // 粗さを、第21章の式に合わせて置き換えた近似。第27章で、材質の値をそのまま使う式に替える。
    const float alpha = std::max(material.roughness * material.roughness, 0.03f);
    return {
        .color = material.color,
        .specular = 0.1f + 0.5f * material.metallic,
        .shininess = 2.0f / (alpha * alpha) - 2.0f + 0.01f,
    };
}
} // namespace

GpuModel::GpuModel(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors,
                   const MipGenerator& mips, const Model& model)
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
            const Texture& texture = textures_.emplace_back(device, queue, commands, descriptors, mips,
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
            .mesh = Mesh(device, queue, commands, part.mesh, (L"Model Part " + std::to_wstring(i)).c_str()),
            .material = {.constants = ToConstants(material), .texture = view(material.image)},
        });
    }
}

void GpuModel::Draw(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer, const Float4x4& world) const
{
    for (const ModelInstance& instance : instances_)
    {
        const Part& part = parts_[instance.part];
        ObjectConstants constants = part.material.constants;
        constants.world = instance.world * world;
        renderer.Draw(list, part.mesh, constants, part.material.texture);
    }
}
