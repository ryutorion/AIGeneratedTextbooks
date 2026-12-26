#pragma once

#include "gmem/Config.h"

#include <cstddef>
#include <cstdint>
#include <new>

//------------------------------------------------------------------------------
// グローバルな operator new / delete の使用を数え、禁止した範囲で使われたら知らせる仕組み。
//
// 使い方：実行ファイルの .cpp のどれか1つに、次のマクロを1回だけ書く（グローバルな new / delete が置き換わる）
//   GMEM_DEFINE_GLOBAL_NEW_HOOKS()
// そのうえで、new を使ってはいけない範囲を ScopedForbidGlobalNew で囲む。
//------------------------------------------------------------------------------

namespace gmem {

// これまでにグローバルな operator new が呼ばれた回数（全スレッドの合計）
[[nodiscard]] std::uint64_t GlobalNewCount() noexcept;

// 生きている間、このスレッドでのグローバルな operator new をアサートの失敗として知らせる
class ScopedForbidGlobalNew
{
public:
    ScopedForbidGlobalNew() noexcept;
    ~ScopedForbidGlobalNew();
    ScopedForbidGlobalNew(const ScopedForbidGlobalNew&) = delete;
    ScopedForbidGlobalNew& operator=(const ScopedForbidGlobalNew&) = delete;
};

namespace detail {

// 置き換えた operator new / delete から呼ぶ
[[nodiscard]] void* GlobalNewHook(std::size_t size, std::size_t alignment) noexcept;
void GlobalDeleteHook(void* ptr, bool aligned) noexcept;

} // namespace detail
} // namespace gmem

// 置き換えるのは、単体の確保・解放の 4 つだけでよい。配列版、nothrow 版、大きさ付きの delete の
// 既定の実装は、これらを呼ぶように決められている
#define GMEM_DEFINE_GLOBAL_NEW_HOOKS()                                                         \
    void* operator new(std::size_t size)                                                      \
    {                                                                                         \
        if (void* ptr = ::gmem::detail::GlobalNewHook(size, 0))                               \
        {                                                                                     \
            return ptr;                                                                       \
        }                                                                                     \
        throw std::bad_alloc();                                                               \
    }                                                                                         \
    void* operator new(std::size_t size, std::align_val_t alignment)                          \
    {                                                                                         \
        if (void* ptr = ::gmem::detail::GlobalNewHook(size, static_cast<std::size_t>(alignment))) \
        {                                                                                     \
            return ptr;                                                                       \
        }                                                                                     \
        throw std::bad_alloc();                                                               \
    }                                                                                         \
    void operator delete(void* ptr) noexcept                                                  \
    {                                                                                         \
        ::gmem::detail::GlobalDeleteHook(ptr, false);                                         \
    }                                                                                         \
    void operator delete(void* ptr, std::align_val_t) noexcept                                \
    {                                                                                         \
        ::gmem::detail::GlobalDeleteHook(ptr, true);                                          \
    }
