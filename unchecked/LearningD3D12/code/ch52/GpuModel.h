#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"
#include "LinearMath.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "MipGenerator.h"
#include "Model.h"
#include "ObjectList.h"
#include "Texture.h"

#include <windows.h>
#include <d3d12.h>

#include <vector>

// VRAMに置いたモデル。形と画像を持ち、まとめて描く。
class GpuModel
{
public:
    // 画像の読み込みと、転送が終わるまで待つ。起動時に使う。
    // 形はgeometryに加えるだけで、送らない。
    GpuModel(GeometryPool& geometry, const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
             DescriptorHeap& descriptors, const MipGenerator& mips, const Model& model);

    // 描く物の一覧に、すべての部品を加える。worldは、モデル全体を置く場所。
    void AddTo(ObjectList& objects, const Float4x4& world) const;

private:
    std::vector<Texture> textures_;
    std::vector<ObjectConstants> parts_; // worldは、描くときに埋める
    std::vector<ModelInstance> instances_;
};
