#pragma once

#include "gmem/Allocator.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// New / Delete：アロケータで確保して、コンストラクタ・デストラクタを呼ぶ
//------------------------------------------------------------------------------

// allocator で T を作る。確保に失敗したら nullptr（例外は投げない）
template <class T, Allocator A, class... Args>
[[nodiscard]] T* New(A& allocator, Args&&... args)
{
    void* memory = allocator.Allocate(sizeof(T), alignof(T));
    if (memory == nullptr)
    {
        return nullptr;
    }
    return std::construct_at(static_cast<T*>(memory), std::forward<Args>(args)...);
}

// New で作った object を壊して、allocator に返す。nullptr なら何もしない
template <class T, Allocator A>
void Delete(A& allocator, T* object) noexcept
{
    if (object == nullptr)
    {
        return;
    }
    // 基底クラスのポインタで渡された場合に備えて、オブジェクト全体の先頭を求める。
    // 多重継承では、基底クラスの部分はオブジェクトの途中にあることがある
    void* memory = object;
    if constexpr (std::is_polymorphic_v<T>)
    {
        memory = dynamic_cast<void*>(object);
    }
    std::destroy_at(object); // 仮想デストラクタなら、派生クラスのデストラクタが呼ばれる
    allocator.Deallocate(memory);
}

//------------------------------------------------------------------------------
// NewArray / DeleteArray：配列。要素の数を、配列の直前の見えない場所（ヘッダ）に記録しておく
//
//   [詰め物][要素の数][要素0][要素1]...
//                     ↑返すポインタ
//------------------------------------------------------------------------------

namespace detail {

template <class T>
inline constexpr std::size_t kArrayAlignment = std::max(alignof(T), alignof(std::size_t));

// 要素の数を書く場所から、配列の先頭までのバイト数（配列のアライメントに合わせる）
template <class T>
inline constexpr std::size_t kArrayHeaderSize = AlignUp(sizeof(std::size_t), kArrayAlignment<T>);

} // namespace detail

// allocator で、count 個の T を値初期化した配列を作る。失敗したら nullptr
template <class T, Allocator A>
[[nodiscard]] T* NewArray(A& allocator, std::size_t count)
{
    constexpr std::size_t header = detail::kArrayHeaderSize<T>;
    if (count > (SIZE_MAX - header) / sizeof(T))
    {
        return nullptr;
    }
    auto* memory = static_cast<std::byte*>(allocator.Allocate(header + count * sizeof(T), detail::kArrayAlignment<T>));
    if (memory == nullptr)
    {
        return nullptr;
    }
    ::new (memory + header - sizeof(std::size_t)) std::size_t(count);
    T* array = reinterpret_cast<T*>(memory + header);
    std::uninitialized_value_construct_n(array, count);
    return array;
}

// NewArray で作った配列の要素の数
template <class T>
[[nodiscard]] std::size_t ArrayCount(const T* array) noexcept
{
    return *std::launder(
        reinterpret_cast<const std::size_t*>(reinterpret_cast<const std::byte*>(array) - sizeof(std::size_t)));
}

// NewArray で作った配列の要素を、作ったのと逆の順番で壊して、allocator に返す
template <class T, Allocator A>
void DeleteArray(A& allocator, T* array) noexcept
{
    if (array == nullptr)
    {
        return;
    }
    const std::size_t count = ArrayCount(array);
    for (std::size_t i = count; i > 0; --i)
    {
        std::destroy_at(array + (i - 1));
    }
    allocator.Deallocate(reinterpret_cast<std::byte*>(array) - detail::kArrayHeaderSize<T>);
}

//------------------------------------------------------------------------------
// UniquePtr：アロケータに返す std::unique_ptr
//------------------------------------------------------------------------------

template <Allocator A>
class AllocatorDeleter
{
public:
    AllocatorDeleter() noexcept = default;
    explicit AllocatorDeleter(A& allocator) noexcept : m_allocator(&allocator) {}

    template <class T>
    void operator()(T* object) const noexcept
    {
        Delete(*m_allocator, object);
    }

private:
    A* m_allocator = nullptr;
};

template <class T, Allocator A>
using UniquePtr = std::unique_ptr<T, AllocatorDeleter<A>>;

// allocator で T を作り、UniquePtr に入れて返す。失敗したら空の UniquePtr
template <class T, Allocator A, class... Args>
[[nodiscard]] UniquePtr<T, A> MakeUnique(A& allocator, Args&&... args)
{
    return UniquePtr<T, A>(New<T>(allocator, std::forward<Args>(args)...), AllocatorDeleter<A>(allocator));
}

} // namespace gmem
