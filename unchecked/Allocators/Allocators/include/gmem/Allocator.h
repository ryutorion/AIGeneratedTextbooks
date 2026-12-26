#pragma once

#include "gmem/Alignment.h"

#include <concepts>
#include <cstddef>
#include <string_view>

namespace gmem {

//------------------------------------------------------------------------------
// アロケータの契約（本書のすべてのアロケータが守る約束）
//
// void* Allocate(std::size_t size, std::size_t alignment) noexcept
//   - alignment は 2 のべき乗であること（違反はアサート）
//   - 成功すると、alignment の倍数のアドレスから size バイト以上使えるメモリを返す
//   - 失敗すると nullptr を返す。例外は投げず、プログラムも止めない
//   - size が 0 のときは nullptr を返してもよい
//
// void Deallocate(void* ptr) noexcept
//   - ptr は同じアロケータの Allocate が返したもので、まだ解放していないこと
//   - nullptr を渡すと何もしない
//   - 個別の解放ができないアロケータ（リニアなど）では何もしない
//------------------------------------------------------------------------------

template <class A>
concept Allocator = requires(A& allocator, std::size_t size, std::size_t alignment, void* ptr) {
    { allocator.Allocate(size, alignment) } noexcept -> std::same_as<void*>;
    { allocator.Deallocate(ptr) } noexcept -> std::same_as<void>;
};

// ポインタが自分の管理するメモリかどうかを答えられるアロケータ
template <class A>
concept OwningAllocator = Allocator<A> && requires(const A& allocator, const void* ptr) {
    { allocator.Owns(ptr) } noexcept -> std::same_as<bool>;
};

// 確保したメモリを一度にすべて解放できるアロケータ
template <class A>
concept ResettableAllocator = Allocator<A> && requires(A& allocator) {
    { allocator.Reset() } noexcept -> std::same_as<void>;
};

//------------------------------------------------------------------------------
// IAllocator
//   実行時にアロケータを差し替えたい場面のための抽象インターフェース。
//   公開関数は非仮想で、実装は protected な仮想関数（Do...）で行う（NVI イディオム）。
//------------------------------------------------------------------------------

class IAllocator
{
public:
    IAllocator(const IAllocator&) = delete;
    IAllocator& operator=(const IAllocator&) = delete;
    virtual ~IAllocator() = default;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        return DoAllocate(size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr != nullptr)
        {
            DoDeallocate(ptr);
        }
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return DoOwns(ptr);
    }

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

protected:
    explicit IAllocator(std::string_view name) noexcept : m_name(name) {}

    virtual void* DoAllocate(std::size_t size, std::size_t alignment) noexcept = 0;
    virtual void DoDeallocate(void* ptr) noexcept = 0;
    virtual bool DoOwns(const void* ptr) const noexcept = 0;

private:
    std::string_view m_name; // 文字列リテラルなど、アロケータより長く生きる文字列を渡すこと
};

//------------------------------------------------------------------------------
// AllocatorAdapter<A>
//   concept を満たす具体的なアロケータを、IAllocator として使えるようにする。
//   アロケータ本体は所有せず、参照するだけ。
//------------------------------------------------------------------------------

template <Allocator A>
class AllocatorAdapter final : public IAllocator
{
public:
    AllocatorAdapter(A& allocator, std::string_view name) noexcept : IAllocator(name), m_allocator(&allocator) {}

    [[nodiscard]] A& Get() const noexcept
    {
        return *m_allocator;
    }

protected:
    void* DoAllocate(std::size_t size, std::size_t alignment) noexcept override
    {
        return m_allocator->Allocate(size, alignment);
    }

    void DoDeallocate(void* ptr) noexcept override
    {
        m_allocator->Deallocate(ptr);
    }

    bool DoOwns(const void* ptr) const noexcept override
    {
        if constexpr (OwningAllocator<A>)
        {
            return m_allocator->Owns(ptr);
        }
        else
        {
            return false;
        }
    }

private:
    A* m_allocator;
};

// IAllocator 自身も Allocator concept を満たす
static_assert(OwningAllocator<IAllocator>);

} // namespace gmem
