#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"
#include "LinearMath.h"
#include "Mesh.h"
#include "MipGenerator.h"
#include "RenderQueue.h"
#include "ResidencyManager.h"
#include "Texture.h"
#include "WorkerPool.h"

#include <windows.h>

#include <cstddef>
#include <vector>

// 場面の手前側にある、大きな絵が両側に並ぶ通路。
class Gallery
{
public:
    static constexpr int Count = 48;
    static constexpr UINT PictureSize = 2048; // 縮めた段も合わせて、1枚で約21MB
    static constexpr UINT ThumbnailSize = 64;

    Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
            DescriptorHeap& descriptors, const MipGenerator& mips, WorkerPool& workers);

    // すべての絵を、一覧に加える。写っていて近い絵から、limitに収まる分だけ、大きい画像を使う。
    // cubeは、1辺が1の立方体。フレームごとに1回、GPUの枠が空いた後に呼ぶ。
    void AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection, const Float3& cameraPosition,
               UINT64 limit);

    // 直前のフレームで、大きい画像を使った絵と、写っていた絵の数。
    struct Usage
    {
        std::size_t sharp = 0;
        std::size_t visible = 0;
    };
    const Usage& LastUsage() const { return usage_; }

private:
    struct Picture
    {
        Float3 center;
        Texture texture;
        Texture thumbnail; // 小さい画像。いつでも使える
    };
    std::vector<Picture> pictures_;
    ResidencyManager residency_; // 番号は、pictures_と同じ
    Usage usage_;
};
