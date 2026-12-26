#include "MaterialShow.h"

#include "Files.h"

#include <algorithm>
#include <format>
#include <utility>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr unsigned FramesPerMaterial = 10; // この枚数ごとに、1つ現れる

ObjectConstants PlaceMaterial(std::size_t index)
{
    const float column = static_cast<float>(index % 8);
    const float row = static_cast<float>(index / 8);
    return {.world = Scaling({0.2f, 0.2f, 0.2f}) * Translation({(column - 3.5f) * 0.45f, 2.1f - row * 0.45f, -1.2f}),
            .color = {0.1f + 0.1f * column, 0.35f, 0.8f - 0.2f * row, 1.0f},
            .roughness = 0.45f};
}
} // namespace

MaterialShow::MaterialShow(const MeshRenderer& meshes) : meshes_(meshes)
{
    for (std::size_t i = 0; i < Count; ++i)
    {
        materials_[i].shader = ReadFileBytes(ExecutableFolder() / L"Shaders" / std::format(L"MaterialPS{}.cso", i));
    }
}

void MaterialShow::Start(ReleaseQueue& releases)
{
    for (Material& material : materials_)
    {
        releases.Retire(std::exchange(material.pipeline, nullptr)); // 前のフレームで、まだ使っている
    }
    visible_ = 0;
    frame_ = 0;
    running_ = true;
}

void MaterialShow::Update(UploadRing& uploads)
{
    if (!running_)
    {
        return;
    }
    if (frame_++ % FramesPerMaterial == 0)
    {
        visible_ = std::min(visible_ + 1, Count);
    }

    const auto objects = uploads.AllocateArray<ObjectConstants>(visible_);
    for (std::size_t i = 0; i < visible_; ++i)
    {
        objects.cpu[i] = PlaceMaterial(i);
        Material& material = materials_[i];
        if (!material.pipeline) // 描く直前に作る。できるまで、このフレームは進まない
        {
            material.pipeline = meshes_.CreateVariant(material.shader, std::format(L"Material {}", i).c_str());
        }
    }
    objects_ = objects.gpu;
}

void MaterialShow::Draw(ID3D12GraphicsCommandList* list, const Mesh& sphere, D3D12_GPU_DESCRIPTOR_HANDLE texture) const
{
    if (visible_ == 0)
    {
        return;
    }
    meshes_.SetTexture(list, texture);
    sphere.Bind(list);
    for (std::size_t i = 0; i < visible_; ++i)
    {
        list->SetPipelineState(materials_[i].pipeline.Get());
        meshes_.SetObjects(list, objects_ + i * sizeof(ObjectConstants));
        sphere.Draw(list, 1);
    }
}
