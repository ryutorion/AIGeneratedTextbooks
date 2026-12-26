#include "Gallery.h"

#include "Log.h"
#include "Picture.h"

#include <chrono>
#include <format>

Gallery::Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                 DescriptorHeap& descriptors, const MipGenerator& mips, WorkerPool& workers)
{
    const auto start = std::chrono::steady_clock::now();
    pictures_.reserve(Count);
    for (int i = 0; i < Count; ++i)
    {
        // 左の端から右へ、3ごとに、向かい合わせで2枚ずつ並べる。
        const float x = -34.5f + static_cast<float>(i / 2) * 3.0f;
        const float z = i % 2 == 0 ? -27.0f : -33.0f;
        pictures_.push_back({{x, 1.6f, z},
                             Texture(device, memory, queue, commands, descriptors, mips,
                                     MakePicture(i, PictureSize, workers), std::format(L"Picture {}", i).c_str())});
    }
    Log("絵の準備      : {}枚、{:.0f}ミリ秒", Count,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

void Gallery::AddTo(RenderQueue& queue, const Mesh& cube) const
{
    for (const Picture& picture : pictures_)
    {
        queue.Add(cube, picture.texture.View(),
                  {.world = Scaling({2.4f, 2.4f, 0.1f}) * Translation(picture.center), .roughness = 0.6f});
    }
}
