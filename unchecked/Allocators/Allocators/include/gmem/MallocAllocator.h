#pragma once

#include "gmem/Alignment.h"

#include <malloc.h>

#include <algorithm>
#include <cstddef>

namespace gmem {

//------------------------------------------------------------------------------
// MallocAllocator
//   CRT のヒープ（_aligned_malloc / _aligned_free）を Allocator concept に合わせたもの。
//   本書の原則（起動時に確保したメモリだけを使う）には従わない。
//   テストとベンチマークで、比較の基準（ベースライン）として使うためだけのもの。
//------------------------------------------------------------------------------

class MallocAllocator
{
public:
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        if (size == 0)
        {
            return nullptr;
        }
        // _aligned_malloc で確保したメモリは _aligned_free で解放する必要があるので、
        // アライメントによらず常に _aligned_malloc を使う
        return ::_aligned_malloc(size, std::max(alignment, kDefaultAlignment));
    }

    void Deallocate(void* ptr) noexcept
    {
        ::_aligned_free(ptr); // nullptr なら何もしない
    }
};

} // namespace gmem
