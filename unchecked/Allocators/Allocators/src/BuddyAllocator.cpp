#include "gmem/BuddyAllocator.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ブロックの番号（index）は、最小ブロックを単位にしたオフセット（offset / minBlockSize）。
// order k のブロックは 2^k 個の最小ブロックからなり、その index は 2^k の倍数になる。
// 相方（バディ）の index は index ^ 2^k で求まる。
//------------------------------------------------------------------------------

namespace {

std::size_t BlockCountFor(std::size_t capacity, std::size_t minBlockSize) noexcept
{
    if (minBlockSize == 0 || capacity < minBlockSize)
    {
        return 0;
    }
    return std::bit_floor(capacity / minBlockSize); // 2 のべき乗に切り下げる
}

} // namespace

std::size_t BuddyAllocator::MetadataSize(std::size_t capacity, std::size_t minBlockSize) noexcept
{
    const std::size_t count = BlockCountFor(capacity, minBlockSize);
    // next と prev（4 バイト × 2）を先に置き、状態（1 バイト）を後ろに置く
    return count * (2 * sizeof(std::uint32_t) + sizeof(std::uint8_t));
}

BuddyAllocator::BuddyAllocator(std::size_t capacity, std::size_t minBlockSize, void* metadata,
                               std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(minBlockSize), "minBlockSize は 2 のべき乗であること");
    const std::size_t count = BlockCountFor(capacity, minBlockSize);
    if (count == 0 || count > kNil || metadataSize < MetadataSize(capacity, minBlockSize) ||
        !IsAligned(metadata, alignof(std::uint32_t)))
    {
        GMEM_ASSERT(count == 0, "サイドテーブルが足りないか、そろっていません");
        return;
    }

    m_minBlockSize = minBlockSize;
    m_maxOrder = static_cast<std::uint32_t>(std::countr_zero(count));
    GMEM_ASSERT(m_maxOrder < kMaxOrderCount);

    auto* bytes = static_cast<std::byte*>(metadata);
    m_next = reinterpret_cast<std::uint32_t*>(bytes);
    m_prev = m_next + count;
    m_state = reinterpret_cast<std::uint8_t*>(m_prev + count);
    Reset();
}

BuddyAllocator::BuddyAllocator(BuddyAllocator&& other) noexcept
    : m_state(std::exchange(other.m_state, nullptr)),
      m_next(std::exchange(other.m_next, nullptr)),
      m_prev(std::exchange(other.m_prev, nullptr)),
      m_minBlockSize(std::exchange(other.m_minBlockSize, 0)),
      m_maxOrder(std::exchange(other.m_maxOrder, 0)),
      m_nonEmptyOrders(std::exchange(other.m_nonEmptyOrders, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0))
{
    std::copy(std::begin(other.m_heads), std::end(other.m_heads), std::begin(m_heads));
}

BuddyAllocator& BuddyAllocator::operator=(BuddyAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_state = std::exchange(other.m_state, nullptr);
        m_next = std::exchange(other.m_next, nullptr);
        m_prev = std::exchange(other.m_prev, nullptr);
        m_minBlockSize = std::exchange(other.m_minBlockSize, 0);
        m_maxOrder = std::exchange(other.m_maxOrder, 0);
        m_nonEmptyOrders = std::exchange(other.m_nonEmptyOrders, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        std::copy(std::begin(other.m_heads), std::end(other.m_heads), std::begin(m_heads));
    }
    return *this;
}

void BuddyAllocator::Reset() noexcept
{
    if (m_state == nullptr)
    {
        return;
    }
    const std::size_t count = std::size_t{1} << m_maxOrder;
    std::memset(m_state, kNotStart, count);
    std::fill(std::begin(m_heads), std::end(m_heads), kNil);
    m_nonEmptyOrders = 0;
    m_freeBytes = 0;
    PushFree(0, m_maxOrder); // 全体を1つの空きブロックにする
}

//------------------------------------------------------------------------------
// order ごとの空きリスト（サイドテーブルの中の、番号でつないだ双方向リスト）
//------------------------------------------------------------------------------

void BuddyAllocator::PushFree(std::uint32_t index, std::uint32_t order) noexcept
{
    m_state[index] = static_cast<std::uint8_t>(order + 1);
    m_prev[index] = kNil;
    m_next[index] = m_heads[order];
    if (m_heads[order] != kNil)
    {
        m_prev[m_heads[order]] = index;
    }
    m_heads[order] = index;
    m_nonEmptyOrders |= 1u << order;
    m_freeBytes += m_minBlockSize << order;
}

void BuddyAllocator::RemoveFree(std::uint32_t index, std::uint32_t order) noexcept
{
    if (m_prev[index] != kNil)
    {
        m_next[m_prev[index]] = m_next[index];
    }
    else
    {
        m_heads[order] = m_next[index];
    }
    if (m_next[index] != kNil)
    {
        m_prev[m_next[index]] = m_prev[index];
    }
    if (m_heads[order] == kNil)
    {
        m_nonEmptyOrders &= ~(1u << order);
    }
    m_state[index] = kNotStart;
    m_freeBytes -= m_minBlockSize << order;
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

std::uint64_t BuddyAllocator::AllocateOffset(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (m_state == nullptr || size == 0 || size > Capacity() || alignment > Capacity())
    {
        return kInvalidOffset;
    }

    // order k のブロックのオフセットは、ブロックの大きさ（minBlockSize × 2^k）の倍数になる。
    // そこで、アライメントもブロックの大きさに含めてしまえば、自然にそろう
    const std::uint32_t order = OrderFor(std::max(size, alignment));

    // order 以上で、空きリストが空でない最小の order をビットマップで探す
    const std::uint32_t candidates = m_nonEmptyOrders & (~0u << order);
    if (candidates == 0)
    {
        return kInvalidOffset;
    }
    std::uint32_t current = static_cast<std::uint32_t>(std::countr_zero(candidates));
    const std::uint32_t index = m_heads[current];
    RemoveFree(index, current);

    // 必要な大きさになるまで半分に分割し、後ろ半分（相方）を空きリストに戻す
    while (current > order)
    {
        --current;
        PushFree(index + (1u << current), current);
    }

    m_state[index] = static_cast<std::uint8_t>(kUsedFlag | order);
    return static_cast<std::uint64_t>(index) * m_minBlockSize;
}

void BuddyAllocator::DeallocateOffset(std::uint64_t offset) noexcept
{
    if (m_state == nullptr || offset >= Capacity() || offset % m_minBlockSize != 0)
    {
        GMEM_ASSERT(false, "このアロケータが確保したオフセットではありません");
        return;
    }

    auto index = static_cast<std::uint32_t>(offset / m_minBlockSize);
    if ((m_state[index] & kUsedFlag) == 0) [[unlikely]]
    {
        GMEM_ASSERT(false, "二重解放か、確保していないオフセットです");
        return;
    }
    std::uint32_t order = m_state[index] & ~kUsedFlag;
    m_state[index] = kNotStart;

    // 相方が「同じ order の空きブロック」である限り、結合して上の order へ進む
    while (order < m_maxOrder)
    {
        const std::uint32_t buddy = index ^ (1u << order);
        if (m_state[buddy] != order + 1)
        {
            break; // 相方は使用中か、さらに分割されている
        }
        RemoveFree(buddy, order);
        index = std::min(index, buddy); // 結合したブロックの先頭は、2つのうち小さいほう
        ++order;
    }
    PushFree(index, order);
}

std::size_t BuddyAllocator::BlockSizeOf(std::uint64_t offset) const noexcept
{
    if (m_state == nullptr || offset >= Capacity() || offset % m_minBlockSize != 0)
    {
        return 0;
    }
    const std::uint8_t state = m_state[offset / m_minBlockSize];
    return (state & kUsedFlag) != 0 ? m_minBlockSize << (state & ~kUsedFlag) : 0;
}

std::size_t BuddyAllocator::FreeBlockCount(std::uint32_t order) const noexcept
{
    std::size_t count = 0;
    for (std::uint32_t index = m_heads[order]; index != kNil; index = m_next[index])
    {
        ++count;
    }
    return count;
}

bool BuddyAllocator::Validate() const noexcept
{
    if (m_state == nullptr)
    {
        return true;
    }

    // 1. 先頭から順に、ブロックの並びをたどる
    const std::size_t count = std::size_t{1} << m_maxOrder;
    std::size_t freeBytes = 0;
    std::size_t freeBlocks = 0;
    for (std::size_t index = 0; index < count;)
    {
        const std::uint8_t state = m_state[index];
        std::uint32_t order = 0;
        if ((state & kUsedFlag) != 0)
        {
            order = state & ~kUsedFlag;
        }
        else if (state != kNotStart)
        {
            order = state - 1u;
            freeBytes += m_minBlockSize << order;
            ++freeBlocks;
            // 結合し忘れ：相方も同じ order の空きなら、本来は1つになっているはず
            const std::size_t buddy = index ^ (std::size_t{1} << order);
            if (order < m_maxOrder && m_state[buddy] == state)
            {
                return false;
            }
        }
        else
        {
            return false; // ブロックの先頭のはずの場所が、先頭になっていない
        }
        if (order > m_maxOrder || index % (std::size_t{1} << order) != 0)
        {
            return false; // ブロックの位置が、大きさの倍数になっていない
        }
        // ブロックの内側は「先頭ではない」になっている
        for (std::size_t inner = index + 1; inner < index + (std::size_t{1} << order); ++inner)
        {
            if (m_state[inner] != kNotStart)
            {
                return false;
            }
        }
        index += std::size_t{1} << order;
    }

    // 2. 空きリストとビットマップが、ブロックの並びと一致するか確かめる
    std::size_t listed = 0;
    for (std::uint32_t order = 0; order <= m_maxOrder; ++order)
    {
        const bool bit = (m_nonEmptyOrders >> order) & 1;
        if (bit != (m_heads[order] != kNil))
        {
            return false;
        }
        std::uint32_t previous = kNil;
        for (std::uint32_t index = m_heads[order]; index != kNil; index = m_next[index])
        {
            if (m_prev[index] != previous || m_state[index] != order + 1)
            {
                return false;
            }
            previous = index;
            ++listed;
        }
    }
    return listed == freeBlocks && freeBytes == m_freeBytes;
}

} // namespace gmem
