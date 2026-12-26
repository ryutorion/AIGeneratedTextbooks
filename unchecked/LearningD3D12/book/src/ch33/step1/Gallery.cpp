#include "Gallery.h"

#include "Files.h"
#include "Log.h"
#include "TextureUpload.h"
#include "Visibility.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>

namespace
{
// ビルドのときに作った絵。EXEはcode/章/bin/構成にあるので、3つ上がcodeになる。
std::filesystem::path PicturePath(int number)
{
    return ExecutableFolder() / L"../../../pictures" / std::format(L"{:02}.texture", number);
}
} // namespace

Gallery::Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                 DescriptorHeap& descriptors)
    : residency_(device)
{
    const auto start = std::chrono::steady_clock::now();
    pictures_.reserve(Count);
    for (int i = 0; i < Count; ++i)
    {
        // 左の端から右へ、3ごとに、向かい合わせで2枚ずつ並べる。
        const float x = -34.5f + static_cast<float>(i / 2) * 3.0f;
        const float z = i % 2 == 0 ? -27.0f : -33.0f;
        const auto load = [&](UINT firstMip) -> Texture
        {
            return {device, descriptors,
                    LoadTextureFile(device, memory, queue, commands, PicturePath(i), firstMip)};
        };
        pictures_.push_back({{x, 1.6f, z}, load(0), load(ThumbnailMip)});
        residency_.Add(pictures_.back().texture.Heap());
    }
    Log("絵の準備      : {}枚、{:.0f}ミリ秒", Count,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

void Gallery::AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection,
                    const Float3& cameraPosition, UINT64 limit)
{
    constexpr float radius = 1.75f; // 絵を囲む球
    std::vector<std::size_t> visible;
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        if (IsSphereVisible(viewProjection, pictures_[i].center, radius))
        {
            visible.push_back(i);
        }
    }
    std::ranges::sort(visible, {}, [&](std::size_t i) { return Length(pictures_[i].center - cameraPosition); });
    residency_.Update(visible, limit);

    // 写っていない絵も、影は落とす。色は見えないので、小さい画像でよい。
    std::vector<bool> isSharp(pictures_.size(), false);
    usage_ = {.visible = visible.size()};
    for (const std::size_t i : visible)
    {
        isSharp[i] = residency_.Use(i);
        usage_.sharp += isSharp[i] ? 1 : 0;
    }
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        const Picture& picture = pictures_[i];
        queue.Add(cube, (isSharp[i] ? picture.texture : picture.thumbnail).View(),
                  {.world = Scaling({2.4f, 2.4f, 0.1f}) * Translation(picture.center), .roughness = 0.6f});
    }
}
