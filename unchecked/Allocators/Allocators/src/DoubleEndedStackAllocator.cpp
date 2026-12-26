#include "gmem/DoubleEndedStackAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

DoubleEndedStackAllocator::DoubleEndedStackAllocator(void* buffer, std::size_t size) noexcept
    : m_begin(static_cast<std::byte*>(buffer)), m_capacity(size), m_upper(size)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
}

DoubleEndedStackAllocator::DoubleEndedStackAllocator(ArenaRegion& region) noexcept
    : DoubleEndedStackAllocator(region.Base(), region.Size())
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "DoubleEndedStackAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

DoubleEndedStackAllocator::DoubleEndedStackAllocator(DoubleEndedStackAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_lower(std::exchange(other.m_lower, 0)),
      m_upper(std::exchange(other.m_upper, 0)),
      m_peak(std::exchange(other.m_peak, 0)),
      m_lowerTop(std::exchange(other.m_lowerTop, nullptr)),
      m_upperTop(std::exchange(other.m_upperTop, nullptr))
{
}

DoubleEndedStackAllocator& DoubleEndedStackAllocator::operator=(DoubleEndedStackAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_lower = std::exchange(other.m_lower, 0);
        m_upper = std::exchange(other.m_upper, 0);
        m_peak = std::exchange(other.m_peak, 0);
        m_lowerTop = std::exchange(other.m_lowerTop, nullptr);
        m_upperTop = std::exchange(other.m_upperTop, nullptr);
    }
    return *this;
}

void DoubleEndedStackAllocator::Deallocate(StackEnd end, void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }

    const Footer*& top = end == StackEnd::Lower ? m_lowerTop : m_upperTop;
    if (top == nullptr || top->block != ptr) [[unlikely]]
    {
        GMEM_ASSERT(false, "DoubleEndedStackAllocator は、同じ端で確保と逆の順番（LIFO）でしか解放できません");
        return;
    }

    // 巻き戻すとフッタも解放されるので、先に読み出しておく
    const Footer footer = *top;
    RewindTo(end, Marker{footer.before, footer.previous});
}

void DoubleEndedStackAllocator::RewindTo(StackEnd end, const Marker& marker) noexcept
{
    if (end == StackEnd::Lower)
    {
        GMEM_ASSERT(marker.offset <= m_lower, "マーカーが現在の位置より先にあります");
        DebugFill(m_begin + marker.offset, m_lower - marker.offset, kFreedFill);
        m_lower = marker.offset;
        m_lowerTop = marker.top;
    }
    else
    {
        GMEM_ASSERT(marker.offset >= m_upper && marker.offset <= m_capacity, "マーカーが現在の位置より先にあります");
        DebugFill(m_begin + m_upper, marker.offset - m_upper, kFreedFill);
        m_upper = marker.offset;
        m_upperTop = marker.top;
    }
}

} // namespace gmem
