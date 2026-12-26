#include "gmem/ThreadCachedPool.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <mutex>

namespace gmem {

//------------------------------------------------------------------------------
// スレッドのスロット
//------------------------------------------------------------------------------

namespace detail {
namespace {

// 使用中のスロットをビットで表す（ビット i が 1 ならスロット i は使用中）
std::atomic<std::uint64_t> g_usedSlots{0};

std::uint32_t ClaimSlot() noexcept
{
    std::uint64_t used = g_usedSlots.load(std::memory_order_relaxed);
    for (;;)
    {
        const std::uint64_t freeBits = ~used;
        if (freeBits == 0)
        {
            return kNoThreadSlot;
        }
        const auto slot = static_cast<std::uint32_t>(std::countr_zero(freeBits));
        // acquire：前にこのスロットを使っていたスレッドが在庫に書いた内容を見る
        if (g_usedSlots.compare_exchange_weak(used, used | (std::uint64_t{1} << slot), std::memory_order_acquire,
                                              std::memory_order_relaxed))
        {
            return slot;
        }
    }
}

// スレッドが終わるときにデストラクタでスロットを返す
struct SlotHolder
{
    std::uint32_t slot = ClaimSlot();

    ~SlotHolder()
    {
        if (slot != kNoThreadSlot)
        {
            // release：このスレッドが在庫に書いた内容を、次にスロットを使うスレッドに見せる
            g_usedSlots.fetch_and(~(std::uint64_t{1} << slot), std::memory_order_release);
        }
    }
};

} // namespace

std::uint32_t ThisThreadSlot() noexcept
{
    thread_local SlotHolder holder;
    return holder.slot;
}

} // namespace detail

//------------------------------------------------------------------------------
// ThreadCachedPool
//------------------------------------------------------------------------------

ThreadCachedPool::ThreadCachedPool(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                                   std::size_t blockAlignment, void* metadata, std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");
    m_blockAlignment = std::max(blockAlignment, alignof(void*));
    m_blockSize = AlignUp(std::max(blockSize, sizeof(void*)), m_blockAlignment);

    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, m_blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t count = bufferSize > padding ? (bufferSize - padding) / m_blockSize : 0;
    m_blockCount = std::min(count, metadataSize / sizeof(void*));
    GMEM_ASSERT(m_blockCount == count, "倉庫の管理領域が足りません");
    m_depot = static_cast<void**>(metadata);
}

bool ThreadCachedPool::Refill(Cache& cache) noexcept
{
    std::lock_guard guard(m_depotLock);

    // 1. 倉庫のスタックから、まとめて取ってくる
    const auto fromDepot = static_cast<std::uint32_t>(std::min<std::size_t>(m_depotCount, kBatchSize));
    m_depotCount -= fromDepot;
    std::memcpy(cache.blocks, m_depot + m_depotCount, fromDepot * sizeof(void*));
    cache.count = fromDepot;

    // 2. 足りなければ、まだ一度も使っていないブロックを切り出す
    while (cache.count < kBatchSize && m_untouched < m_blockCount)
    {
        cache.blocks[cache.count++] = m_begin + m_untouched * m_blockSize;
        ++m_untouched;
    }
    return cache.count > 0;
}

void ThreadCachedPool::Flush(Cache& cache, std::uint32_t count) noexcept
{
    count = std::min(count, cache.count);
    cache.count -= count;
    ReturnToDepot(cache.blocks + cache.count, count);
}

void* ThreadCachedPool::AllocateFromDepot() noexcept
{
    std::lock_guard guard(m_depotLock);
    if (m_depotCount > 0)
    {
        return m_depot[--m_depotCount];
    }
    if (m_untouched < m_blockCount)
    {
        return m_begin + m_untouched++ * m_blockSize;
    }
    return nullptr;
}

void ThreadCachedPool::ReturnToDepot(void* const* blocks, std::uint32_t count) noexcept
{
    std::lock_guard guard(m_depotLock);
    GMEM_ASSERT(m_depotCount + count <= m_blockCount, "倉庫があふれました（二重解放の可能性があります）");
    std::memcpy(m_depot + m_depotCount, blocks, count * sizeof(void*));
    m_depotCount += count;
}

void ThreadCachedPool::FlushThisThread() noexcept
{
    const std::uint32_t slot = detail::ThisThreadSlot();
    if (slot != detail::kNoThreadSlot)
    {
        Flush(m_caches[slot].value, kCacheCapacity);
    }
}

void ThreadCachedPool::FlushAllUnsafe() noexcept
{
    for (auto& cache : m_caches)
    {
        Flush(cache.value, kCacheCapacity);
    }
}

std::size_t ThreadCachedPool::DepotFreeCount() const noexcept
{
    std::lock_guard guard(const_cast<SrwLock&>(m_depotLock));
    return m_depotCount + (m_blockCount - m_untouched);
}

} // namespace gmem
