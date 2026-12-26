#pragma once

// 第28章 ケーススタディ：ECS のコンポーネントストレージ（チャンクのプール）
//   コンポーネントは型ごとに数が大きく変わり（弾は数千、ボスは 1 つ）、毎フレーム先頭から順にたどる。
//   → 型ごとに「隙間なく詰めた配列」（dense array）に置き、配列は固定の大きさ（16KB）のチャンクに分ける。
//     チャンクは、すべてのコンポーネントの型で共有するプールから借りる。
//     - 配列が伸びても再確保とコピーが起きない（チャンクを足すだけ）。ポインタも動かない
//     - ある型が減って空いたチャンクは、別の型が使える（型ごとの予算を固定しなくてよい）
//     - チャンクの中は隙間なく詰まっているので、順にたどるとキャッシュに優しい

#include "gmem/Assert.h"
#include "gmem/PoolAllocator.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <utility>

namespace mini {

using Entity = std::uint32_t;
inline constexpr std::uint32_t kInvalidIndex = 0xFFFF'FFFF;

template <class T>
class ComponentArray
{
public:
    static constexpr std::size_t kMaxChunks = 1024;

    // chunks：共有するチャンクのプール。sparse：エンティティの番号 → 配列の位置の表（エンティティの最大数の大きさ）
    ComponentArray(gmem::PoolAllocator& chunks, std::span<std::uint32_t> sparse) noexcept
        : m_chunks(chunks), m_sparse(sparse), m_perChunk(chunks.BlockSize() / sizeof(Slot))
    {
        GMEM_ASSERT(m_perChunk > 0, "チャンクがコンポーネントより小さい");
        std::ranges::fill(m_sparse, kInvalidIndex);
    }

    ~ComponentArray()
    {
        while (m_size > 0)
        {
            RemoveLast();
        }
    }

    ComponentArray(const ComponentArray&) = delete;
    ComponentArray& operator=(const ComponentArray&) = delete;

    // エンティティにコンポーネントを付ける。チャンクを借りられなければ nullptr
    template <class... Args>
    T* Add(Entity entity, Args&&... args) noexcept
    {
        GMEM_ASSERT(entity < m_sparse.size() && m_sparse[entity] == kInvalidIndex, "すでに付いているか、範囲外です");
        const std::size_t chunk = m_size / m_perChunk;
        if (chunk >= m_chunkCount)
        {
            void* block = chunk < kMaxChunks ? m_chunks.AllocateBlock() : nullptr;
            if (block == nullptr)
            {
                return nullptr;
            }
            m_chunkTable[m_chunkCount++] = static_cast<Slot*>(block);
        }
        Slot* slot = std::construct_at(SlotAt(m_size), entity, std::forward<Args>(args)...);
        m_sparse[entity] = static_cast<std::uint32_t>(m_size++);
        return &slot->value;
    }

    // エンティティからコンポーネントを外す。末尾のコンポーネントを空いた位置に移して、隙間をなくす
    void Remove(Entity entity) noexcept
    {
        const std::uint32_t index = m_sparse[entity];
        GMEM_ASSERT(index != kInvalidIndex, "付いていないコンポーネントを外そうとしました");
        Slot* hole = SlotAt(index);
        Slot* last = SlotAt(m_size - 1);
        if (hole != last)
        {
            hole->value = std::move(last->value);
            hole->entity = last->entity;
            m_sparse[hole->entity] = index;
        }
        m_sparse[entity] = kInvalidIndex;
        RemoveLast();
    }

    [[nodiscard]] T* Get(Entity entity) noexcept
    {
        const std::uint32_t index = entity < m_sparse.size() ? m_sparse[entity] : kInvalidIndex;
        return index == kInvalidIndex ? nullptr : &SlotAt(index)->value;
    }

    // すべてのコンポーネントについて function(entity, component) を呼ぶ。チャンクごとに、先頭から順にたどる
    template <class Function>
    void ForEach(Function&& function)
    {
        std::size_t remaining = m_size;
        for (std::size_t c = 0; c < m_chunkCount && remaining > 0; ++c)
        {
            const std::size_t count = remaining < m_perChunk ? remaining : m_perChunk;
            Slot* slots = m_chunkTable[c];
            for (std::size_t i = 0; i < count; ++i)
            {
                function(slots[i].entity, slots[i].value);
            }
            remaining -= count;
        }
    }

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] std::size_t ChunkCount() const noexcept
    {
        return m_chunkCount;
    }

private:
    struct Slot
    {
        template <class... Args>
        explicit Slot(Entity e, Args&&... args) : entity(e), value(std::forward<Args>(args)...)
        {
        }

        Entity entity;
        T value;
    };

    Slot* SlotAt(std::size_t index) noexcept
    {
        return &m_chunkTable[index / m_perChunk][index % m_perChunk];
    }

    void RemoveLast() noexcept
    {
        std::destroy_at(SlotAt(m_size - 1));
        --m_size;
        // 末尾のチャンクが空になったら、共有のプールに返す（ほかの型が使えるように）
        if (m_size % m_perChunk == 0 && m_chunkCount > m_size / m_perChunk)
        {
            m_chunks.Deallocate(m_chunkTable[--m_chunkCount]);
        }
    }

    gmem::PoolAllocator& m_chunks;
    std::span<std::uint32_t> m_sparse;
    std::size_t m_perChunk;
    std::size_t m_size = 0;
    std::size_t m_chunkCount = 0;
    std::array<Slot*, kMaxChunks> m_chunkTable{};
};

} // namespace mini
