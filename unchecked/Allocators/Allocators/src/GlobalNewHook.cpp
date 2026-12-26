#include "gmem/GlobalNewHook.h"

#include "gmem/Assert.h"

#include <malloc.h>

#include <atomic>
#include <cstdlib>

namespace gmem {
namespace {

std::atomic<std::uint64_t> g_newCount{0};
thread_local int t_forbidDepth = 0; // 0 より大きければ、このスレッドでは new が禁止されている
thread_local bool t_insideHook = false; // アサートのハンドラの中で new が呼ばれても、繰り返し知らせない

} // namespace

std::uint64_t GlobalNewCount() noexcept
{
    return g_newCount.load(std::memory_order_relaxed);
}

ScopedForbidGlobalNew::ScopedForbidGlobalNew() noexcept
{
    ++t_forbidDepth;
}

ScopedForbidGlobalNew::~ScopedForbidGlobalNew()
{
    --t_forbidDepth;
}

namespace detail {

void* GlobalNewHook(std::size_t size, std::size_t alignment) noexcept
{
    g_newCount.fetch_add(1, std::memory_order_relaxed);
    if (t_forbidDepth > 0 && !t_insideHook)
    {
        t_insideHook = true;
        GMEM_ASSERT(false, "禁止された範囲で、グローバルな operator new が使われました");
        t_insideHook = false;
    }
    if (size == 0)
    {
        size = 1; // 大きさ 0 の new も、異なるポインタを返す決まり
    }
    // アライメント付きの new は _aligned_malloc、普通の new は malloc で確保する
    return alignment == 0 ? std::malloc(size) : ::_aligned_malloc(size, alignment);
}

void GlobalDeleteHook(void* ptr, bool aligned) noexcept
{
    if (aligned)
    {
        ::_aligned_free(ptr);
    }
    else
    {
        std::free(ptr);
    }
}

} // namespace detail
} // namespace gmem
