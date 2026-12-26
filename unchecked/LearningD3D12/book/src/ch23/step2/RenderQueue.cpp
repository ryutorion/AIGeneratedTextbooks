#include "RenderQueue.h"

#include <algorithm>

void RenderQueue::Submit(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer, const Float3& cameraPosition)
{
    keys_.clear();
    for (std::uint32_t i = 0; i < items_.size(); ++i)
    {
        const Item& item = items_[i];
        const auto& m = item.constants.world.m;
        const Float3 toCamera = Float3{m[3][0], m[3][1], m[3][2]} - cameraPosition; // 4行目が、置いた位置
        keys_.push_back({item.texture.ptr, item.mesh, Dot(toCamera, toCamera), i});
    }
    std::ranges::sort(keys_);

    // 前の物と同じ設定は、繰り返さない。
    const Key* previous = nullptr;
    for (const Key& key : keys_)
    {
        const Item& item = items_[key.item];
        if (!previous || previous->texture != key.texture)
        {
            renderer.SetTexture(list, item.texture);
        }
        if (!previous || previous->mesh != key.mesh)
        {
            item.mesh->Bind(list);
        }
        renderer.SetObject(list, item.constants);
        item.mesh->Draw(list);
        previous = &key;
    }
}
