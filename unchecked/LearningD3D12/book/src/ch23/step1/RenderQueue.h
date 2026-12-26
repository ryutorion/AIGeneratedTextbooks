#pragma once

#include "Mesh.h"
#include "MeshRenderer.h"

#include <windows.h>
#include <d3d12.h>

#include <cstddef>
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

    // MeshRenderer::Beginの後で呼ぶ。
    void Submit(ID3D12GraphicsCommandList* list, const MeshRenderer& renderer) const;

private:
    struct Item
    {
        const Mesh* mesh = nullptr;
        D3D12_GPU_DESCRIPTOR_HANDLE texture{};
        ObjectConstants constants;
    };

    std::vector<Item> items_; // Clearしても、確保したメモリは残る
};
