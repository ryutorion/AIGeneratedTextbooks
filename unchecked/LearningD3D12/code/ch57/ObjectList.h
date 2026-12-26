#pragma once

#include "MeshRenderer.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <span>
#include <vector>

// 1フレームで場面にある、すべての物。写るかどうかは、GPUが決める。
class ObjectList
{
public:
    void Clear()
    {
        objects_.clear();
        solidCount_ = 0;
    }
    // 三角形のまま描く物。AddBushより先に、すべて加える。
    void Add(const ObjectConstants& object)
    {
        objects_.push_back(object);
        ++solidCount_;
    }
    // レイで描く茂み。
    void AddBush(const ObjectConstants& object) { objects_.push_back(object); }
    std::span<const ObjectConstants> All() const { return objects_; }
    UINT Count() const { return static_cast<UINT>(objects_.size()); }
    UINT SolidCount() const { return solidCount_; }

    // GPUへ渡し、番地を返す。
    D3D12_GPU_VIRTUAL_ADDRESS Write(UploadRing& ring) const
    {
        const auto objects = ring.AllocateArray<ObjectConstants>(objects_.size());
        std::ranges::copy(objects_, objects.cpu.begin());
        return objects.gpu;
    }

private:
    std::vector<ObjectConstants> objects_; // Clearしても、確保したメモリは残る
    UINT solidCount_ = 0;
};
