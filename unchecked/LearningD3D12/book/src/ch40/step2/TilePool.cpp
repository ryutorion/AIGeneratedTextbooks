#include "TilePool.h"

#include <numeric>

TileSet::~TileSet()
{
    if (pool_)
    {
        pool_->free_.insert(pool_->free_.end(), tiles_.begin(), tiles_.end());
    }
}

TilePool::TilePool(const Device& device, UINT tileCount, const wchar_t* name) : capacity_(tileCount), free_(tileCount)
{
    const D3D12_HEAP_DESC desc{
        .SizeInBytes = UINT64{tileCount} * TileSize,
        .Properties = {.Type = D3D12_HEAP_TYPE_DEFAULT},
        .Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | D3D12_HEAP_FLAG_CREATE_NOT_ZEROED,
    };
    device.Check(device.Get()->CreateHeap(&desc, IID_PPV_ARGS(&heap_)), "CreateHeap");
    device.Check(heap_->SetName(name), "ID3D12Heap::SetName");
    std::iota(free_.rbegin(), free_.rend(), 0u); // 後ろから貸すので、小さい番号を後ろに置く
}

std::optional<TileSet> TilePool::Allocate(UINT count)
{
    if (free_.size() < count)
    {
        return std::nullopt;
    }
    const auto first = free_.end() - count;
    std::vector<UINT> tiles(first, free_.end());
    free_.erase(first, free_.end());
    return TileSet(*this, std::move(tiles));
}
