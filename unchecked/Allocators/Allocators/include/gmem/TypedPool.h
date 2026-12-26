#pragma once

#include "gmem/PoolAllocator.h"

#include <cstddef>
#include <memory>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// TypedPool<T>
//   T 専用のプール。ブロックの大きさとアライメントを T から決め、
//   確保と同時にコンストラクタを、解放と同時にデストラクタを呼ぶ。
//   コンストラクタが例外を投げることは想定しない。
//------------------------------------------------------------------------------

template <class T>
class TypedPool
{
public:
    TypedPool() noexcept = default;

    TypedPool(void* buffer, std::size_t bufferSize) noexcept : m_pool(buffer, bufferSize, sizeof(T), alignof(T)) {}

    explicit TypedPool(ArenaRegion& region) noexcept : m_pool(region, sizeof(T), alignof(T)) {}

    // T を作る。空きがなければ nullptr
    template <class... Args>
    [[nodiscard]] T* Create(Args&&... args)
    {
        void* block = m_pool.AllocateBlock();
        if (block == nullptr)
        {
            return nullptr;
        }
        return std::construct_at(static_cast<T*>(block), std::forward<Args>(args)...);
    }

    // T を壊してブロックを返す。nullptr なら何もしない
    void Destroy(T* object) noexcept
    {
        if (object == nullptr)
        {
            return;
        }
        std::destroy_at(object);
        m_pool.Deallocate(object);
    }

    [[nodiscard]] bool Owns(const T* object) const noexcept
    {
        return m_pool.IsBlockPointer(object);
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_pool.BlockCount();
    }

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_pool.UsedBlocks();
    }

    [[nodiscard]] PoolAllocator& Allocator() noexcept
    {
        return m_pool;
    }

private:
    PoolAllocator m_pool;
};

} // namespace gmem
