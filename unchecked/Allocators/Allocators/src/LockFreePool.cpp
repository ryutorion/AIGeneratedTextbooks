#include "gmem/LockFreePool.h"

#include <immintrin.h>

#include <algorithm>
#include <memory>

namespace gmem {
namespace {

// CAS に失敗したら、少し待ってからやり直す（指数バックオフ）。
// 失敗した全スレッドがすぐにやり直すと、先頭のキャッシュラインの奪い合いがさらに激しくなる
class Backoff
{
public:
    void Wait() noexcept
    {
        for (std::uint32_t i = 0; i < m_spins; ++i)
        {
            _mm_pause();
        }
        m_spins = m_spins < 64 ? m_spins * 2 : 64;
    }

private:
    std::uint32_t m_spins = 1;
};

} // namespace

LockFreePool::LockFreePool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                           void* metadata, std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");
    m_blockAlignment = blockAlignment;
    m_blockSize = AlignUp(std::max<std::size_t>(blockSize, 1), blockAlignment);

    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t count = bufferSize > padding ? (bufferSize - padding) / m_blockSize : 0;
    const std::size_t limit = std::min<std::size_t>(count, metadataSize / sizeof(std::atomic<std::uint32_t>));
    GMEM_ASSERT(limit == count, "サイドテーブルが足りません");
    m_blockCount = static_cast<std::uint32_t>(std::min<std::size_t>(limit, kNil - 1));

    // サイドテーブルの atomic を作る（使うときではなく、ここで全部作っておく）
    m_next = static_cast<std::atomic<std::uint32_t>*>(metadata);
    for (std::uint32_t i = 0; i < m_blockCount; ++i)
    {
        std::construct_at(&m_next[i], kNil);
    }
}

void* LockFreePool::AllocateBlock() noexcept
{
    // 1. 空きブロックのスタックから Pop する
    Backoff backoff;
    std::uint64_t head = m_head.load(std::memory_order_acquire);
    while (IndexOf(head) != kNil)
    {
        const std::uint32_t index = IndexOf(head);
        // 次のブロックを読む。この間に他のスレッドが index を Pop・Push し直しても、
        // 先頭のタグが変わるので、下の CAS は失敗する（ABA を防ぐ）
        const std::uint32_t next = m_next[index].load(std::memory_order_relaxed);
        const std::uint64_t newHead = Pack(next, TagOf(head) + 1);
        if (m_head.compare_exchange_weak(head, newHead, std::memory_order_acquire, std::memory_order_acquire))
        {
            std::byte* block = BlockAt(index);
            DebugFill(block, m_blockSize, kAllocatedFill);
            return block;
        }
        // 失敗したら head に最新の先頭が入っているので、少し待ってからやり直す
        backoff.Wait();
    }

    // 2. スタックが空なら、まだ一度も使っていないブロックを切り出す
    const std::uint32_t untouched = m_untouched.fetch_add(1, std::memory_order_relaxed);
    if (untouched < m_blockCount)
    {
        std::byte* block = BlockAt(untouched);
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }
    m_untouched.store(m_blockCount, std::memory_order_relaxed); // 増えすぎないように止めておく

    // 3. 切り出す間に、他のスレッドが解放したかもしれないので、もう一度だけスタックを見る
    head = m_head.load(std::memory_order_acquire);
    while (IndexOf(head) != kNil)
    {
        const std::uint32_t index = IndexOf(head);
        const std::uint32_t next = m_next[index].load(std::memory_order_relaxed);
        if (m_head.compare_exchange_weak(head, Pack(next, TagOf(head) + 1), std::memory_order_acquire,
                                         std::memory_order_acquire))
        {
            std::byte* block = BlockAt(index);
            DebugFill(block, m_blockSize, kAllocatedFill);
            return block;
        }
    }
    return nullptr;
}

void LockFreePool::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr) && static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_begin) % m_blockSize == 0,
                "このプールのブロックの先頭ではありません");

    const auto index = static_cast<std::uint32_t>(static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_begin) /
                                                  m_blockSize);
    DebugFill(ptr, m_blockSize, kFreedFill);

    // スタックに Push する。release で、ブロックへの書き込み（埋め尽くしなど）を次に Pop するスレッドに見せる
    Backoff backoff;
    std::uint64_t head = m_head.load(std::memory_order_relaxed);
    for (;;)
    {
        m_next[index].store(IndexOf(head), std::memory_order_relaxed);
        if (m_head.compare_exchange_weak(head, Pack(index, TagOf(head) + 1), std::memory_order_release,
                                         std::memory_order_relaxed))
        {
            return;
        }
        backoff.Wait();
    }
}

std::uint32_t LockFreePool::CountFreeBlocksUnsafe() const noexcept
{
    std::uint32_t count = 0;
    for (std::uint32_t index = IndexOf(m_head.load()); index != kNil; index = m_next[index].load())
    {
        ++count;
    }
    const std::uint32_t untouched = std::min(m_untouched.load(), m_blockCount);
    return count + (m_blockCount - untouched);
}

} // namespace gmem
