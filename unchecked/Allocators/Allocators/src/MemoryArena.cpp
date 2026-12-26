#include "gmem/MemoryArena.h"

#include <algorithm>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ArenaRegion
//------------------------------------------------------------------------------

MemoryResult<void> ArenaRegion::Grow(std::size_t bytes) noexcept
{
    if (bytes > m_size)
    {
        return std::unexpected(MemoryError::LimitExceeded); // 予算超過
    }

    // コミットの回数（システムコールの回数）を減らすため、まとめてコミットする
    const std::size_t newCommittedSize = std::min(AlignUp(bytes, m_commitGranularity), m_size);
    const auto result = m_memory->Commit(m_offset + m_committedSize, newCommittedSize - m_committedSize);
    if (!result)
    {
        return result;
    }
    m_committedSize = newCommittedSize;
    return {};
}

void ArenaRegion::Shrink(std::size_t bytes) noexcept
{
    const std::size_t keepSize = std::min(AlignUp(bytes, GetPageSize()), m_size);
    if (keepSize >= m_committedSize)
    {
        return;
    }
    m_memory->Decommit(m_offset + keepSize, m_committedSize - keepSize);
    m_committedSize = keepSize;
}

//------------------------------------------------------------------------------
// MemoryArena
//------------------------------------------------------------------------------

MemoryArena::~MemoryArena()
{
    Shutdown();
}

MemoryResult<void> MemoryArena::Initialize(const ArenaDesc& desc) noexcept
{
    if (IsInitialized())
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }

    auto memory = VirtualMemory::Reserve(desc.reserveSize);
    if (!memory)
    {
        return std::unexpected(memory.error());
    }

    m_memory = std::move(*memory);
    m_regionCount = 0;
    m_nextOffset = 0;
    m_guardPages = desc.guardPages;
    return {};
}

void MemoryArena::Shutdown() noexcept
{
    m_memory.Release();
    m_regions = {};
    m_regionCount = 0;
    m_nextOffset = 0;
}

MemoryResult<ArenaRegion*> MemoryArena::CreateRegion(const RegionDesc& desc) noexcept
{
    const std::size_t pageSize = GetPageSize();

    if (!IsInitialized() || desc.size == 0 || desc.name.empty() || FindRegion(desc.name) != nullptr)
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (desc.commitPolicy == CommitPolicy::OnDemand &&
        (desc.commitGranularity == 0 || !IsAligned(desc.commitGranularity, pageSize)))
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (m_regionCount == kMaxRegions)
    {
        return std::unexpected(MemoryError::LimitExceeded);
    }

    // 領域の大きさと、後ろに置くガードページを合わせて、残りのアドレス空間に収まるか確かめる
    const std::size_t guardSize = m_guardPages ? pageSize : 0;
    if (desc.size > RemainingSize() || AlignUp(desc.size, pageSize) + guardSize > RemainingSize())
    {
        return std::unexpected(MemoryError::OutOfAddressSpace);
    }
    const std::size_t regionSize = AlignUp(desc.size, pageSize);

    ArenaRegion region;
    region.m_memory = &m_memory;
    region.m_base = m_memory.Base() + m_nextOffset;
    region.m_offset = m_nextOffset;
    region.m_size = regionSize;
    region.m_name = desc.name;
    region.m_commitPolicy = desc.commitPolicy;
    region.m_commitGranularity = desc.commitPolicy == CommitPolicy::OnDemand ? desc.commitGranularity : regionSize;

    if (desc.commitPolicy == CommitPolicy::Upfront)
    {
        const auto committed = m_memory.Commit(region.m_offset, regionSize);
        if (!committed)
        {
            return std::unexpected(committed.error());
        }
        region.m_committedSize = regionSize;

        if (desc.prefault)
        {
            // 各ページに1回ずつ書き込み、ページフォールトを起動時に済ませておく。
            // volatile にして、書き込みが最適化で消されないようにする。
            volatile std::byte* bytes = region.m_base;
            for (std::size_t offset = 0; offset < regionSize; offset += pageSize)
            {
                bytes[offset] = std::byte{0};
            }
        }
    }

    // ガードページはコミットせずに予約のまま残す。アクセスするとアクセス違反になる。
    m_nextOffset += regionSize + guardSize;

    m_regions[m_regionCount] = region;
    return &m_regions[m_regionCount++];
}

ArenaRegion* MemoryArena::FindRegion(std::string_view name) noexcept
{
    for (std::size_t i = 0; i < m_regionCount; ++i)
    {
        if (m_regions[i].Name() == name)
        {
            return &m_regions[i];
        }
    }
    return nullptr;
}

ArenaRegion* MemoryArena::FindRegionContaining(const void* ptr) noexcept
{
    for (std::size_t i = 0; i < m_regionCount; ++i)
    {
        if (m_regions[i].Contains(ptr))
        {
            return &m_regions[i];
        }
    }
    return nullptr;
}

std::size_t MemoryArena::TotalCommittedSize() const noexcept
{
    std::size_t total = 0;
    for (const ArenaRegion& region : Regions())
    {
        total += region.CommittedSize();
    }
    return total;
}

} // namespace gmem
