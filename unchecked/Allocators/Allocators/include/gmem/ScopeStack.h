#pragma once

#include "gmem/LinearAllocator.h"

#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ScopeStack
//   リニアアロケータの上で、スコープを抜けるときにデストラクタを呼ぶ仕組み。
//   デストラクタが必要なオブジェクトを作るときは、オブジェクトの直前に「後片付けの記録」（ファイナライザ）を置き、
//   記録をつないだリストを作る。スコープが壊れるとき、記録を新しい順にたどってデストラクタを呼び、
//   最後にリニアアロケータを巻き戻す。
//   トリビアルに破棄できる型には記録を作らないので、リニアアロケータと同じコストで確保できる。
//   （Andreas Fredriksson「Scope Stack Allocation」の考え方）
//------------------------------------------------------------------------------

class ScopeStack
{
public:
    // allocator の現在の位置から始まるスコープを作る
    explicit ScopeStack(LinearAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    // スコープを抜ける：作ったオブジェクトを新しい順に壊し、メモリを巻き戻す
    ~ScopeStack()
    {
        for (Finalizer* finalizer = m_finalizers; finalizer != nullptr;)
        {
            Finalizer* next = finalizer->next;
            finalizer->destroy(ObjectOf(finalizer));
            finalizer = next;
        }
        m_allocator.RewindTo(m_marker);
    }

    ScopeStack(const ScopeStack&) = delete;
    ScopeStack& operator=(const ScopeStack&) = delete;

    // T を作る。デストラクタはスコープを抜けるときに呼ばれる。失敗したら nullptr
    template <class T, class... Args>
    [[nodiscard]] T* New(Args&&... args)
    {
        if constexpr (std::is_trivially_destructible_v<T>)
        {
            // 後片付けが要らないので、記録を作らない
            void* memory = m_allocator.Allocate(sizeof(T), alignof(T));
            return memory != nullptr ? std::construct_at(static_cast<T*>(memory), std::forward<Args>(args)...)
                                     : nullptr;
        }
        else
        {
            // [記録][詰め物][T] の順に置く。記録からオブジェクトの位置は一定のバイト数で求まる
            constexpr std::size_t offset = ObjectOffset<T>();
            void* memory = m_allocator.Allocate(offset + sizeof(T), std::max(alignof(Finalizer), alignof(T)));
            if (memory == nullptr)
            {
                return nullptr;
            }
            T* object = std::construct_at(reinterpret_cast<T*>(static_cast<std::byte*>(memory) + offset),
                                          std::forward<Args>(args)...);
            // コンストラクタが成功してから記録をつなぐ（例外で途中で抜けたら、壊す必要がない）
            m_finalizers = ::new (memory) Finalizer{&DestroyObject<T>, m_finalizers, offset};
            return object;
        }
    }

    // デストラクタの要らない生のメモリ
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_allocator.Allocate(size, alignment);
    }

private:
    struct Finalizer
    {
        void (*destroy)(void* object); // オブジェクトの型に合わせたデストラクタの呼び出し
        Finalizer* next;               // 1つ前に作ったオブジェクトの記録
        std::size_t objectOffset;      // 記録からオブジェクトまでのバイト数
    };

    template <class T>
    static constexpr std::size_t ObjectOffset() noexcept
    {
        return AlignUp(sizeof(Finalizer), alignof(T));
    }

    template <class T>
    static void DestroyObject(void* object) noexcept
    {
        std::destroy_at(static_cast<T*>(object));
    }

    static void* ObjectOf(Finalizer* finalizer) noexcept
    {
        return reinterpret_cast<std::byte*>(finalizer) + finalizer->objectOffset;
    }

    LinearAllocator& m_allocator;
    LinearAllocator::Marker m_marker;
    Finalizer* m_finalizers = nullptr;
};

} // namespace gmem
