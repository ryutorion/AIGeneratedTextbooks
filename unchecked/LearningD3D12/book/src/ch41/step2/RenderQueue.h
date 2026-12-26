#pragma once

#include "LinearMath.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <vector>

// 1フレームで描く物の一覧。集め終えてから、まとめて記録する。
class RenderQueue
{
public:
    void Clear() { items_.clear(); }

    // meshは、Submitが終わるまで生きていること。
    void Add(const Mesh& mesh, D3D12_GPU_DESCRIPTOR_HANDLE texture, const ObjectConstants& constants)
    {
        items_.push_back({&mesh, texture, constants});
    }

    // 加え終えたら呼ぶ。並べ替えて、同じ形と画像の物を1回の描画にまとめる。
    void Prepare(UploadRing& ring, const Float3& cameraPosition);

    // Prepareと、MeshRendererのBeginの後で呼ぶ。同じ一覧を、何度描いてもよい。
    void Submit(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer) const;

    std::size_t BatchCount() const { return batches_.size(); }

private:
    struct Item
    {
        const Mesh* mesh = nullptr;
        D3D12_GPU_DESCRIPTOR_HANDLE texture{};
        ObjectConstants constants;
    };

    // 並べ替えに使う値。左の項目ほど優先する。物の値は大きいので動かさず、番号だけを並べ替える。
    struct Key
    {
        UINT64 texture = 0;
        const Mesh* mesh = nullptr;
        float distance = 0.0f; // カメラからの距離の2乗
        std::uint32_t item = 0;

        auto operator<=>(const Key&) const = default;
    };

    std::vector<Item> items_; // Clearしても、確保したメモリは残る
    std::vector<Key> keys_;

    // 1回の命令で描く分。
    struct Batch
    {
        const Mesh* mesh = nullptr;
        D3D12_GPU_DESCRIPTOR_HANDLE texture{};
        D3D12_GPU_VIRTUAL_ADDRESS objects = 0;
        UINT count = 0;
    };
    std::vector<Batch> batches_;
};
