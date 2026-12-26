#include "RenderQueue.h"

void RenderQueue::Submit(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer) const
{
    for (const Item& item : items_)
    {
        renderer.Draw(list, *item.mesh, item.constants, item.texture);
    }
}
