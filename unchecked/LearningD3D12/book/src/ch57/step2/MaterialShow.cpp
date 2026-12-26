#include "MaterialShow.h"

#include "Files.h"
#include "Log.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

namespace
{
constexpr unsigned FramesPerMaterial = 10; // この枚数ごとに、1つ現れる

ObjectConstants PlaceMaterial(std::size_t index, UINT texture)
{
    const float column = static_cast<float>(index % 8);
    const float row = static_cast<float>(index / 8);
    return {.world = Scaling({0.2f, 0.2f, 0.2f}) * Translation({(column - 3.5f) * 0.45f, 2.1f - row * 0.45f, -1.2f}),
            .color = {0.1f + 0.1f * column, 0.35f, 0.8f - 0.2f * row, 1.0f},
            .roughness = 0.45f,
            .texture = texture};
}
} // namespace

MaterialShow::MaterialShow(const Device& device, const MeshRenderer& meshes) : device_(device), meshes_(meshes)
{
    for (std::size_t i = 0; i < Count; ++i)
    {
        materials_[i].shader = ReadFileBytes(ExecutableFolder() / L"Shaders" / std::format(L"MaterialPS{}.cso", i));
    }
}

void MaterialShow::Start(Timing timing, ReleaseQueue& releases)
{
    for (Material& material : materials_)
    {
        if (material.request.valid())
        {
            material.request.get(); // 作っている途中なら、できるまで待つ
        }
        releases.Retire(std::exchange(material.pipeline, nullptr)); // 前のフレームで、まだ使っている
    }
    timing_ = timing;
    visible_ = 0;
    frame_ = 0;
    running_ = true;

    if (timing == Timing::Before)
    {
        CreateAll(builder_, nullptr);
    }
    else if (timing == Timing::Library)
    {
        PipelineLibrary library(device_, ExecutableFolder() / L"pipelines.bin");
        CreateAll(builder_, &library);
        library.Save();
    }
}

void MaterialShow::CreateAll(PipelineBuilder& builder, PipelineLibrary* library)
{
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < Count; ++i)
    {
        materials_[i].request = builder.Request([this, i, library] { return Create(i, library); });
    }
    for (Material& material : materials_)
    {
        material.request.wait(); // 途中で例外を投げると、裏のスレッドがlibraryを使い続けてしまう
    }
    for (Material& material : materials_)
    {
        material.pipeline = material.request.get();
    }
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
    Log("PSOを用意     : {}個で{:.2f}ミリ秒", Count, elapsed.count());
}

void MaterialShow::RemoveAll()
{
    for (Material& material : materials_)
    {
        material.pipeline.Reset();
    }
}

void MaterialShow::Update(UploadRing& uploads, UINT texture)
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
        objects.cpu[i] = PlaceMaterial(i, texture);
        Material& material = materials_[i];
        if (material.pipeline)
        {
            continue;
        }
        if (timing_ == Timing::AtDraw) // できるまで、このフレームは進まない
        {
            material.pipeline = Create(i, nullptr);
        }
        else if (!material.request.valid())
        {
            material.request = builder_.Request([this, i] { return Create(i, nullptr); });
        }
        else if (material.request.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            material.pipeline = material.request.get();
        }
    }
    objects_ = objects.gpu;
}

PipelineBuilder::Pipeline MaterialShow::Create(std::size_t index, PipelineLibrary* library) const
{
    return meshes_.CreateVariant(materials_[index].shader, std::format(L"Material {}", index).c_str(),
                                 library);
}

void MaterialShow::Draw(ID3D12GraphicsCommandList* list, const MeshInfo& sphere) const
{
    if (visible_ == 0)
    {
        return;
    }
    meshes_.SetObjects(list, objects_);
    for (std::size_t i = 0; i < visible_; ++i)
    {
        ID3D12PipelineState* pipeline = materials_[i].pipeline.Get();
        list->SetPipelineState(pipeline ? pipeline : meshes_.CommonPipeline()); // まだなら、模様のない共通の物
        list->SetGraphicsRoot32BitConstant(MeshRenderer::DrawParameter, static_cast<UINT>(i), 0);
        list->DrawIndexedInstanced(sphere.indexCount, 1, sphere.firstIndex, sphere.baseVertex, 0);
    }
}
