#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <optional>
#include <span>
#include <utility>
#include <vector>

class TilePool;

// 借りているタイルの番号。続いていなくてもよい。壊れるときに返す。GPUが使い終わってから壊すこと。
class TileSet
{
public:
    TileSet() = default;
    TileSet(TilePool& pool, std::vector<UINT> tiles) : pool_(&pool), tiles_(std::move(tiles)) {}
    ~TileSet();

    TileSet(TileSet&& other) noexcept { *this = std::move(other); }
    TileSet& operator=(TileSet&& other) noexcept
    {
        std::swap(pool_, other.pool_); // 今までのタイルは、otherが壊れるときに返る
        std::swap(tiles_, other.tiles_);
        return *this;
    }

    std::span<const UINT> Tiles() const { return tiles_; }

private:
    TilePool* pool_ = nullptr;
    std::vector<UINT> tiles_;
};

// VRAMのヒープを、64KBのタイルに分けて貸し出す。1つのスレッドから使う。
class TilePool
{
public:
    static constexpr UINT TileSize = D3D12_TILED_RESOURCE_TILE_SIZE_IN_BYTES;

    TilePool(const Device& device, UINT tileCount, const wchar_t* name);

    TilePool(const TilePool&) = delete; // TileSetが、このオブジェクトの番地を覚えている
    TilePool& operator=(const TilePool&) = delete;

    // 足りなければ、空を返す。離れたタイルでもよいので、細切れで借りられないことはない。
    std::optional<TileSet> Allocate(UINT count);

    ID3D12Heap* Heap() const { return heap_.Get(); }
    UINT Capacity() const { return capacity_; }
    UINT FreeCount() const { return static_cast<UINT>(free_.size()); }

private:
    friend class TileSet;

    Microsoft::WRL::ComPtr<ID3D12Heap> heap_;
    UINT capacity_ = 0;
    std::vector<UINT> free_;
};
