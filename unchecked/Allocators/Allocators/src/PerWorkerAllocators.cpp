#include "gmem/PerWorkerAllocators.h"

#include "gmem/MemoryArena.h"

#include <algorithm>

namespace gmem {

namespace {

// 領域を count 個に等分したときの1つ分の大きさ（ページの倍数にそろえる）
std::size_t SliceSize(const ArenaRegion& region, std::uint32_t count) noexcept
{
    return count == 0 ? 0 : AlignDown(region.Size() / count, 4096);
}

bool IsFullyCommitted(const ArenaRegion& region) noexcept
{
    return region.CommittedSize() == region.Size();
}

} // namespace

PerWorkerFrameAllocator::PerWorkerFrameAllocator(ArenaRegion& region, std::uint32_t workerCount,
                                                 std::uint32_t frameCount) noexcept
    : m_workerCount(std::min(workerCount, kMaxWorkers))
{
    GMEM_ASSERT(workerCount <= kMaxWorkers, "ワーカーの数が多すぎます");
    GMEM_ASSERT(IsFullyCommitted(region), "全体がコミット済みの領域（Upfront）を渡すこと");
    if (!IsFullyCommitted(region))
    {
        m_workerCount = 0;
        return;
    }
    // ワーカーごとの領域はページの境界から始まるので、隣のワーカーとキャッシュラインを共有しない
    const std::size_t slice = SliceSize(region, m_workerCount);
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value = FrameAllocator(region.Base() + w * slice, slice, frameCount);
    }
}

void PerWorkerFrameAllocator::BeginFrame() noexcept
{
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value.BeginFrame();
    }
}

std::size_t PerWorkerFrameAllocator::PeakPerFrame() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        peak = std::max(peak, m_allocators[w].value.PeakPerFrame());
    }
    return peak;
}

WorkerScratch::WorkerScratch(ArenaRegion& region, std::uint32_t workerCount) noexcept
    : m_workerCount(std::min(workerCount, kMaxWorkers))
{
    GMEM_ASSERT(workerCount <= kMaxWorkers, "ワーカーの数が多すぎます");
    GMEM_ASSERT(IsFullyCommitted(region), "全体がコミット済みの領域（Upfront）を渡すこと");
    if (!IsFullyCommitted(region))
    {
        m_workerCount = 0;
        return;
    }
    const std::size_t slice = SliceSize(region, m_workerCount);
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        m_allocators[w].value = LinearAllocator(region.Base() + w * slice, slice);
    }
}

std::size_t WorkerScratch::PeakUsed() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t w = 0; w < m_workerCount; ++w)
    {
        peak = std::max(peak, m_allocators[w].value.PeakUsed());
    }
    return peak;
}

} // namespace gmem
