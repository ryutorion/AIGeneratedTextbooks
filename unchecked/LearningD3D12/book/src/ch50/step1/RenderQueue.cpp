#include "RenderQueue.h"

#include <algorithm>
#include <cstddef>

void RenderQueue::Prepare(UploadRing& ring, const Float3& cameraPosition)
{
    keys_.clear();
    for (std::uint32_t i = 0; i < objects_.size(); ++i)
    {
        const auto& m = objects_[i].world.m;
        const Float3 toCamera = Float3{m[3][0], m[3][1], m[3][2]} - cameraPosition; // 4行目が、置いた位置
        keys_.push_back({objects_[i].mesh, Dot(toCamera, toCamera), i});
    }
    std::ranges::sort(keys_);

    // 形が同じ範囲を探しながら進む。
    batches_.clear();
    for (std::size_t begin = 0; begin < keys_.size();)
    {
        const Key& first = keys_[begin];
        std::size_t end = begin + 1;
        while (end < keys_.size() && keys_[end].mesh == first.mesh)
        {
            ++end;
        }

        const auto objects = ring.AllocateArray<ObjectConstants>(end - begin);
        for (std::size_t i = begin; i < end; ++i)
        {
            objects.cpu[i - begin] = objects_[keys_[i].object];
        }
        batches_.push_back({first.mesh, objects.gpu, static_cast<UINT>(end - begin)});
        begin = end;
    }
}

void RenderQueue::Submit(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer, const GeometryPool& geometry) const
{
    geometry.Bind(list);
    for (const Batch& batch : batches_)
    {
        renderer.SetObjects(list, batch.objects);
        const MeshInfo& mesh = geometry.Info(batch.mesh);
        list->DrawIndexedInstanced(mesh.indexCount, batch.count, mesh.firstIndex, mesh.baseVertex, 0);
    }
}
