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
#include "Texture.h"
#include "WorkerPool.h"

#include <windows.h>

#include <vector>

// 場面の手前側にある、大きな絵が両側に並ぶ通路。
class Gallery
{
public:
    static constexpr int Count = 48;
    static constexpr UINT PictureSize = 2048; // 縮めた段も合わせて、1枚で約21MB

    Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
            DescriptorHeap& descriptors, const MipGenerator& mips, WorkerPool& workers);

    // すべての絵を、一覧に加える。cubeは、1辺が1の立方体。
    void AddTo(RenderQueue& queue, const Mesh& cube) const;

private:
    struct Picture
    {
        Float3 center;
        Texture texture;
    };
    std::vector<Picture> pictures_;
};
