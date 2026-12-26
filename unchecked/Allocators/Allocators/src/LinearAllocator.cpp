#include "gmem/LinearAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

LinearAllocator::LinearAllocator(void* buffer, std::size_t size) noexcept
    : m_begin(static_cast<std::byte*>(buffer)), m_capacity(size), m_committed(size)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
}

LinearAllocator::LinearAllocator(ArenaRegion& region) noexcept
    : m_begin(region.Base()), m_capacity(region.Size()), m_committed(region.CommittedSize()), m_region(&region)
{
}

LinearAllocator::LinearAllocator(LinearAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_offset(std::exchange(other.m_offset, 0)),
      m_committed(std::exchange(other.m_committed, 0)),
      m_peak(std::exchange(other.m_peak, 0)),
      m_region(std::exchange(other.m_region, nullptr))
{
}

LinearAllocator& LinearAllocator::operator=(LinearAllocator&& other) noexcept
{
    if (this != &other)
    {
        GMEM_ASAN_UNPOISON(m_begin, m_peak); // 手放すメモリの毒を抜いておく
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_offset = std::exchange(other.m_offset, 0);
        m_committed = std::exchange(other.m_committed, 0);
        m_peak = std::exchange(other.m_peak, 0);
        m_region = std::exchange(other.m_region, nullptr);
    }
    return *this;
}

bool LinearAllocator::CommitUpTo(std::size_t offset) noexcept
{
    // バッファを管理している場合は m_committed == m_capacity なので、ここには来ない
    GMEM_ASSERT(m_region != nullptr);
    if (!m_region->EnsureCommitted(offset))
    {
        return false; // 予算超過、またはコミットの失敗
    }
    m_committed = m_region->CommittedSize();
    return true;
}

void LinearAllocator::TrimCommitted() noexcept
{
    if (m_region == nullptr)
    {
        return;
    }
    m_region->Shrink(m_offset);
    m_committed = m_region->CommittedSize();
}

} // namespace gmem
