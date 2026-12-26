#include "gmem/RelocatableHeap.h"

#include "gmem/MemoryArena.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// ハンドルの表とブロックの構造
//
//   ハンドルの表：[Entry][Entry]...   ハンドルの index 番目が、ブロックの位置（offset）を持つ
//   ヒープ：      [Header|ペイロード][Header|ペイロード]...
//
//   ブロックのヘッダには、そのブロックを指すハンドルの番号を書く（死んだブロックは kDead）。
//   デフラグでブロックを動かしたら、ヘッダの番号から Entry を見つけて offset を書き換える。
//   利用者はハンドルを持っているだけなので、ブロックが動いても気づかない。
//------------------------------------------------------------------------------

namespace {

constexpr std::uint32_t kDead = 0xFFFF'FFFF;        // 死んだブロック（またはピンの手前の隙間）
constexpr std::uint32_t kEndOfList = 0xFFFF'FFFF;   // 空いているハンドルのリストの終わり
constexpr std::uint32_t kAliveEntry = 0xFFFF'FFFE;  // 使用中のハンドルの印

} // namespace

struct RelocatableHeap::Entry
{
    std::size_t offset;      // ブロックの先頭（ヘッダ）の位置
    std::uint32_t generation;
    std::uint32_t nextFree;  // 空いていれば次の空きハンドル、使用中なら kAliveEntry
    std::uint32_t pinCount;
};

struct RelocatableHeap::BlockHeader
{
    std::uint32_t size;        // ブロック全体の大きさ（ヘッダを含む、16 の倍数）
    std::uint32_t handleIndex; // このブロックを指すハンドル。死んでいれば kDead
    std::uint64_t padding;
};
RelocatableHeap::RelocatableHeap(void* buffer, std::size_t size, std::uint32_t maxHandles) noexcept
{
    static_assert(sizeof(BlockHeader) == kHeaderSize);
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    auto* begin = AlignUp(static_cast<std::byte*>(buffer), alignof(Entry));
    const std::size_t tableBytes = AlignUp(sizeof(Entry) * maxHandles, kAlignment);
    auto* heap = AlignUp(begin + tableBytes, kAlignment);
    const auto overhead = static_cast<std::size_t>(heap - static_cast<std::byte*>(buffer));
    if (maxHandles == 0 || size <= overhead)
    {
        GMEM_ASSERT(false, "バッファが小さすぎます");
        return;
    }

    m_entries = reinterpret_cast<Entry*>(begin); // Entry は使うときに作る
    m_maxHandles = std::min(maxHandles, kAliveEntry - 1);
    m_freeHandle = kEndOfList;
    m_heap = heap;
    m_capacity = AlignDown(size - overhead, kAlignment);
}

RelocatableHeap::RelocatableHeap(ArenaRegion& region, std::uint32_t maxHandles) noexcept
    : RelocatableHeap(region.Base(), region.CommittedSize() == region.Size() ? region.Size() : 0, maxHandles)
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(), "RelocatableHeap には全体がコミット済みの領域（Upfront）を渡すこと");
}

RelocatableHeap::Entry* RelocatableHeap::EntryOf(HeapHandle handle) const noexcept
{
    if (handle.index >= m_untouchedHandles)
    {
        return nullptr;
    }
    Entry* entry = &m_entries[handle.index];
    if (entry->nextFree != kAliveEntry || entry->generation != handle.generation)
    {
        return nullptr;
    }
    return entry;
}

RelocatableHeap::BlockHeader* RelocatableHeap::HeaderAt(std::size_t offset) const noexcept
{
    return std::launder(reinterpret_cast<BlockHeader*>(m_heap + offset));
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

HeapHandle RelocatableHeap::Allocate(std::size_t size) noexcept
{
    if (m_heap == nullptr || size == 0 || size > m_capacity)
    {
        return {};
    }
    const std::size_t blockSize = AlignUp(kHeaderSize + size, kAlignment);
    if (blockSize > m_capacity - m_used || blockSize > UINT32_MAX)
    {
        return {}; // 末尾に空きがない
    }

    // ハンドルを用意する
    std::uint32_t index = 0;
    if (m_freeHandle != kEndOfList)
    {
        index = m_freeHandle;
        m_freeHandle = m_entries[index].nextFree;
    }
    else if (m_untouchedHandles < m_maxHandles)
    {
        index = m_untouchedHandles++;
        ::new (&m_entries[index]) Entry{0, 1, 0, 0};
    }
    else
    {
        return {}; // ハンドルが足りない
    }

    // ヒープの末尾から切り出す
    Entry& entry = m_entries[index];
    entry.offset = m_used;
    entry.nextFree = kAliveEntry;
    entry.pinCount = 0;
    ::new (m_heap + m_used) BlockHeader{static_cast<std::uint32_t>(blockSize), index, 0};
    DebugFill(m_heap + m_used + kHeaderSize, size, kAllocatedFill);

    m_used += blockSize;
    m_liveBytes += blockSize;
    ++m_liveCount;
    return {index, entry.generation};
}

bool RelocatableHeap::Free(HeapHandle handle) noexcept
{
    Entry* entry = EntryOf(handle);
    if (entry == nullptr)
    {
        return false;
    }
    GMEM_ASSERT(entry->pinCount == 0, "Pin したままのブロックを解放しようとしています");

    // ブロックには「死んだ」印を付けるだけ。メモリは次のデフラグで詰められる
    BlockHeader* header = HeaderAt(entry->offset);
    header->handleIndex = kDead;
    DebugFill(m_heap + entry->offset + kHeaderSize, header->size - kHeaderSize, kFreedFill);
    m_liveBytes -= header->size;
    --m_liveCount;

    // 末尾のブロックなら、すぐに末尾を戻せる（リニアアロケータの巻き戻しと同じ）
    if (!m_defragmenting && entry->offset + header->size == m_used)
    {
        m_used = entry->offset;
    }

    // ハンドルを空きに戻し、世代を進めて古いハンドルを無効にする
    if (++entry->generation == 0)
    {
        entry->generation = 1;
    }
    entry->nextFree = m_freeHandle;
    m_freeHandle = handle.index;
    return true;
}

void* RelocatableHeap::Get(HeapHandle handle) const noexcept
{
    const Entry* entry = EntryOf(handle);
    return entry != nullptr ? m_heap + entry->offset + kHeaderSize : nullptr;
}

std::size_t RelocatableHeap::SizeOf(HeapHandle handle) const noexcept
{
    const Entry* entry = EntryOf(handle);
    return entry != nullptr ? HeaderAt(entry->offset)->size - kHeaderSize : 0;
}

void RelocatableHeap::Pin(HeapHandle handle) noexcept
{
    if (Entry* entry = EntryOf(handle))
    {
        ++entry->pinCount;
    }
}

void RelocatableHeap::Unpin(HeapHandle handle) noexcept
{
    if (Entry* entry = EntryOf(handle))
    {
        GMEM_ASSERT(entry->pinCount > 0, "Pin していないブロックを Unpin しようとしています");
        --entry->pinCount;
    }
}

//------------------------------------------------------------------------------
// デフラグ（コンパクション）
//
//   [生][死][生][死][死][生]    m_scan で先頭から調べ、生きているブロックを m_compact の位置へ動かす
//   ↓
//   [生][生][生]                 m_used = m_compact に戻す
//
//   途中で止めても、[0, m_compact) は詰め終わった生きているブロック、[m_compact, m_scan) はゴミ、
//   [m_scan, m_used) はまだ調べていないブロック、という状態が保たれる。
//   ゴミの範囲には、ヒープをたどれるように「死んだブロック」のヘッダを1つ書いておく。
//------------------------------------------------------------------------------

std::size_t RelocatableHeap::Defragment(std::size_t maxBytesToMove) noexcept
{
    if (!m_defragmenting)
    {
        if (DeadBytes() == 0)
        {
            return 0; // 詰めるものがない
        }
        m_defragmenting = true;
        m_scan = 0;
        m_compact = 0;
    }

    std::size_t moved = 0;
    while (m_scan < m_used && moved < maxBytesToMove)
    {
        BlockHeader* header = HeaderAt(m_scan);
        const std::uint32_t size = header->size;

        if (header->handleIndex == kDead)
        {
            m_scan += size; // 死んだブロックは飛ばす
            continue;
        }

        Entry& entry = m_entries[header->handleIndex];
        if (entry.pinCount > 0)
        {
            // Pin されたブロックは動かせない。手前の隙間を死んだブロックとして残し、その後ろから詰め直す
            if (m_compact < m_scan)
            {
                ::new (m_heap + m_compact) BlockHeader{static_cast<std::uint32_t>(m_scan - m_compact), kDead, 0};
            }
            m_scan += size;
            m_compact = m_scan;
            continue;
        }

        if (m_compact != m_scan)
        {
            // 生きているブロックを前に動かし、ハンドルの表の位置を書き換える。範囲が重なりうるので memmove
            std::memmove(m_heap + m_compact, m_heap + m_scan, size);
            entry.offset = m_compact;
            moved += size;
        }
        m_compact += size;
        m_scan += size;
    }

    if (m_scan >= m_used)
    {
        // 最後まで調べ終わった。末尾を詰めた位置に戻す
        m_used = m_compact;
        m_defragmenting = false;
    }
    else if (m_compact < m_scan)
    {
        // 途中で止めた。ゴミの範囲を1つの死んだブロックにして、ヒープをたどれるようにしておく
        ::new (m_heap + m_compact) BlockHeader{static_cast<std::uint32_t>(m_scan - m_compact), kDead, 0};
    }
    return moved;
}

void RelocatableHeap::DefragmentAll() noexcept
{
    do
    {
        Defragment(SIZE_MAX);
    } while (m_defragmenting);
}

bool RelocatableHeap::Validate() const noexcept
{
    std::size_t liveBytes = 0;
    std::uint32_t liveCount = 0;
    for (std::size_t offset = 0; offset < m_used;)
    {
        const BlockHeader* header = HeaderAt(offset);
        if (header->size < kHeaderSize || header->size % kAlignment != 0 || header->size > m_used - offset)
        {
            return false;
        }
        if (header->handleIndex != kDead)
        {
            if (header->handleIndex >= m_untouchedHandles)
            {
                return false;
            }
            const Entry& entry = m_entries[header->handleIndex];
            if (entry.nextFree != kAliveEntry || entry.offset != offset)
            {
                return false; // ハンドルの表とブロックの位置が一致しない
            }
            liveBytes += header->size;
            ++liveCount;
        }
        offset += header->size;
    }
    return liveBytes == m_liveBytes && liveCount == m_liveCount;
}

} // namespace gmem
