#include "gmem/FrameAllocator.h"

#include "gmem/MemoryArena.h"

#include <algorithm>

namespace gmem {

FrameAllocator::FrameAllocator(void* buffer, std::size_t size, std::uint32_t frameCount) noexcept
    : m_frameCount(frameCount)
{
    GMEM_ASSERT(frameCount >= 1 && frameCount <= kMaxFrameCount, "frameCount は 1 以上 kMaxFrameCount 以下");
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    m_frameCount = std::clamp(frameCount, 1u, kMaxFrameCount);

    // 各バッファの先頭をキャッシュラインにそろえる。
    // 別々のスレッドが別々のフレームのバッファに触っても、キャッシュラインを共有しないようにする
    auto* begin = static_cast<std::byte*>(buffer);
    std::byte* alignedBegin = AlignUp(begin, kCacheLineSize);
    const auto padding = static_cast<std::size_t>(alignedBegin - begin);
    const std::size_t usable = size > padding ? size - padding : 0;
    const std::size_t perFrame = AlignDown(usable / m_frameCount, kCacheLineSize);

    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        m_buffers[i] = LinearAllocator(alignedBegin + i * perFrame, perFrame);
    }
}

FrameAllocator::FrameAllocator(ArenaRegion& region, std::uint32_t frameCount) noexcept
    : FrameAllocator(region.Base(), region.Size(), frameCount)
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "FrameAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

bool FrameAllocator::Owns(const void* ptr) const noexcept
{
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        if (m_buffers[i].Owns(ptr))
        {
            return true;
        }
    }
    return false;
}

void FrameAllocator::BeginFrame() noexcept
{
    ++m_frameNumber;
    m_current = (m_current + 1) % m_frameCount;
    m_buffers[m_current].Reset(); // frameCount フレーム前のデータを捨てる
}

void FrameAllocator::Reset() noexcept
{
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        m_buffers[i].Reset();
    }
}

std::size_t FrameAllocator::PeakPerFrame() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        peak = std::max(peak, m_buffers[i].PeakUsed());
    }
    return peak;
}

} // namespace gmem
