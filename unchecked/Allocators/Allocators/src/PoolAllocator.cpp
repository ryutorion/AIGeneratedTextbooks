#include "gmem/PoolAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

PoolAllocator::PoolAllocator(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                             std::size_t blockAlignment) noexcept
{
    GMEM_ASSERT(buffer != nullptr || bufferSize == 0, "バッファが nullptr です");
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");

    m_blockAlignment = std::max(blockAlignment, alignof(void*));
    m_blockSize = ComputeBlockSize(blockSize, blockAlignment);

    // 先頭をブロックのアライメントにそろえる。ブロックの大きさはアライメントの倍数なので、
    // 先頭がそろっていれば、すべてのブロックがそろう
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, m_blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t usable = bufferSize > padding ? bufferSize - padding : 0;
    m_capacity = usable / m_blockSize * m_blockSize;
    m_committed = m_capacity;
}

PoolAllocator::PoolAllocator(ArenaRegion& region, std::size_t blockSize, std::size_t blockAlignment) noexcept
    : PoolAllocator(region.Base(), region.Size(), blockSize, blockAlignment)
{
    // 領域の先頭はページ境界にそろっているので、ブロックのアライメントがページサイズ以下なら詰め物は入らない
    m_region = &region;
    m_committed = std::min(region.CommittedSize(), m_capacity);
}

PoolAllocator::PoolAllocator(PoolAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_blockSize(std::exchange(other.m_blockSize, 0)),
      m_blockAlignment(std::exchange(other.m_blockAlignment, 0)),
      m_freeList(std::exchange(other.m_freeList, nullptr)),
      m_untouchedOffset(std::exchange(other.m_untouchedOffset, 0)),
      m_committed(std::exchange(other.m_committed, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0)),
      m_peakUsedBlocks(std::exchange(other.m_peakUsedBlocks, 0)),
      m_region(std::exchange(other.m_region, nullptr))
{
}

PoolAllocator& PoolAllocator::operator=(PoolAllocator&& other) noexcept
{
    if (this != &other)
    {
        GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset);
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_blockSize = std::exchange(other.m_blockSize, 0);
        m_blockAlignment = std::exchange(other.m_blockAlignment, 0);
        m_freeList = std::exchange(other.m_freeList, nullptr);
        m_untouchedOffset = std::exchange(other.m_untouchedOffset, 0);
        m_committed = std::exchange(other.m_committed, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
        m_peakUsedBlocks = std::exchange(other.m_peakUsedBlocks, 0);
        m_region = std::exchange(other.m_region, nullptr);
    }
    return *this;
}

bool PoolAllocator::CommitUpTo(std::size_t offset) noexcept
{
    GMEM_ASSERT(m_region != nullptr);
    if (!m_region->EnsureCommitted(offset))
    {
        return false;
    }
    m_committed = std::min(m_region->CommittedSize(), m_capacity);
    return true;
}

void PoolAllocator::Reset() noexcept
{
    GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset); // 解放済みのブロックの毒を抜いてから埋める
    DebugFill(m_begin, m_untouchedOffset, kFreedFill);
    GMEM_ASAN_POISON(m_begin, m_untouchedOffset);
    m_freeList = nullptr;
    m_untouchedOffset = 0;
    m_usedBlocks = 0;
}

} // namespace gmem
