#include "gmem/AtomicLinearAllocator.h"

#include "gmem/MemoryArena.h"

namespace gmem {

AtomicLinearAllocator::AtomicLinearAllocator(void* buffer, std::size_t size) noexcept
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    // 先頭を 16 バイト境界にそろえ、容量も 16 の倍数にする
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
}

AtomicLinearAllocator::AtomicLinearAllocator(ArenaRegion& region) noexcept
    : AtomicLinearAllocator(region.Base(), region.CommittedSize() == region.Size() ? region.Size() : 0)
{
    // 複数のスレッドから同時にコミットを増やすのは難しいので、全体がコミット済みの領域だけを受け付ける
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "AtomicLinearAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

void AtomicLinearAllocator::Reset() noexcept
{
    GMEM_ASSERT(m_activeUsers.load(std::memory_order_acquire) == 0,
                "このアロケータを使っているスレッドがあるのに Reset しようとしています");
    const std::size_t used = Used();
    m_peak = std::max(m_peak, used);
    DebugFill(m_begin, used, kFreedFill);
    m_offset.store(0, std::memory_order_relaxed);
}

} // namespace gmem
