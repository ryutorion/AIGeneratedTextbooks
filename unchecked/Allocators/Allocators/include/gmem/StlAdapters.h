#pragma once

#include "gmem/Allocator.h"

#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <type_traits>

namespace gmem {

//------------------------------------------------------------------------------
// 実際に使える大きさを答えられるアロケータ。
// UsableSize(size) は、size バイトを確保したときに実際に使えるバイト数（切り上げた後の大きさ）を返す
//------------------------------------------------------------------------------

template <class A>
concept ReportsUsableSize = Allocator<A> && requires(const A& allocator, std::size_t size) {
    { allocator.UsableSize(size) } noexcept -> std::same_as<std::size_t>;
};

//------------------------------------------------------------------------------
// MemoryResourceAdapter<A>
//   本書のアロケータを std::pmr::memory_resource として使えるようにする。
//   std::pmr::vector などの pmr のコンテナに渡せる。
//   pmr の規則では、確保に失敗したら例外を投げる必要がある。失敗したら upstream に頼み、
//   upstream も失敗したら std::bad_alloc を投げる（upstream の既定は null_memory_resource で、必ず投げる）。
//------------------------------------------------------------------------------

template <Allocator A>
class MemoryResourceAdapter final : public std::pmr::memory_resource
{
public:
    explicit MemoryResourceAdapter(A& allocator,
                                   std::pmr::memory_resource* upstream = std::pmr::null_memory_resource()) noexcept
        : m_allocator(&allocator), m_upstream(upstream)
    {
    }

    [[nodiscard]] A& Allocator() const noexcept
    {
        return *m_allocator;
    }

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        if (void* ptr = m_allocator->Allocate(bytes, alignment))
        {
            return ptr;
        }
        return m_upstream->allocate(bytes, alignment); // 失敗したら upstream に頼む（既定では bad_alloc）
    }

    void do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) override
    {
        if constexpr (OwningAllocator<A>)
        {
            if (!m_allocator->Owns(ptr))
            {
                m_upstream->deallocate(ptr, bytes, alignment); // upstream が確保したもの
                return;
            }
        }
        m_allocator->Deallocate(ptr);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override
    {
        return this == &other;
    }

    A* m_allocator;
    std::pmr::memory_resource* m_upstream;
};

//------------------------------------------------------------------------------
// StlAllocator<T, A>
//   本書のアロケータを、標準のアロケータの要件（Allocator requirements）に合わせる。
//   std::vector<T, StlAllocator<T, A>> のように、コンテナの型の一部として使う。
//   pmr と違って仮想関数を通らないので、確保の呼び出しはインライン展開できる。
//------------------------------------------------------------------------------

template <class T, Allocator A>
class StlAllocator
{
public:
    using value_type = T;

    // 同じアロケータを指していれば等しい。コンテナのムーブや swap で使われる
    using is_always_equal = std::false_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;

    explicit StlAllocator(A& allocator) noexcept : m_allocator(&allocator) {}

    // 別の型の StlAllocator からの変換（コンテナが内部のノードの型のアロケータを作るときに使う）
    template <class U>
    StlAllocator(const StlAllocator<U, A>& other) noexcept : m_allocator(&other.Allocator())
    {
    }

    [[nodiscard]] T* allocate(std::size_t count)
    {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
        {
            throw std::bad_array_new_length();
        }
        void* ptr = m_allocator->Allocate(count * sizeof(T), alignof(T));
        if (ptr == nullptr)
        {
            throw std::bad_alloc(); // 標準のアロケータの規則では、失敗は例外で知らせる
        }
        return static_cast<T*>(ptr);
    }

    // C++23：要求以上の数を確保し、実際に確保できた数を返す。
    // アロケータが実際に使える大きさを答えられるなら、その分だけ count を増やして返す
    [[nodiscard]] std::allocation_result<T*> allocate_at_least(std::size_t count)
    {
        T* ptr = allocate(count);
        if constexpr (ReportsUsableSize<A>)
        {
            return {ptr, m_allocator->UsableSize(count * sizeof(T)) / sizeof(T)};
        }
        else
        {
            return {ptr, count};
        }
    }

    void deallocate(T* ptr, std::size_t) noexcept
    {
        m_allocator->Deallocate(ptr);
    }

    [[nodiscard]] A& Allocator() const noexcept
    {
        return *m_allocator;
    }

    template <class U>
    friend bool operator==(const StlAllocator& lhs, const StlAllocator<U, A>& rhs) noexcept
    {
        return &lhs.Allocator() == &rhs.Allocator();
    }

private:
    A* m_allocator;
};

} // namespace gmem
