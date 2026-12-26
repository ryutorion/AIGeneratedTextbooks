#include "gmem/TlsfAllocator.h"

#include "gmem/MemoryArena.h"

#include "BoundaryTagBlock.h"

#include <algorithm>
#include <new>
#include <utility>

namespace gmem {

// ブロックの形式（ヘッダ・フッタ・転送用ヘッダ）は第12章の FreeListAllocator と同じ（BoundaryTagBlock.h）
using namespace detail;

namespace {

constexpr std::size_t kHeaderSize = TlsfAllocator::kHeaderSize;
constexpr std::size_t kFooterSize = TlsfAllocator::kFooterSize;
static_assert(kHeaderSize == kBlockHeaderSize && kFooterSize == kBlockFooterSize);

} // namespace

TlsfAllocator::TlsfAllocator() noexcept = default;

TlsfAllocator::TlsfAllocator(void* buffer, std::size_t size) noexcept
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    Initialize(buffer, size);
}

TlsfAllocator::TlsfAllocator(ArenaRegion& region) noexcept
{
    const bool committed = region.CommittedSize() == region.Size();
    GMEM_ASSERT(committed, "TlsfAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
    Initialize(region.Base(), committed ? region.Size() : 0);
}

TlsfAllocator::TlsfAllocator(TlsfAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_flBitmap(std::exchange(other.m_flBitmap, 0)),
      m_slBitmap(std::exchange(other.m_slBitmap, {})),
      m_heads(std::exchange(other.m_heads, {})),
      m_freeBlocks(std::exchange(other.m_freeBlocks, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0))
{
}

TlsfAllocator& TlsfAllocator::operator=(TlsfAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_flBitmap = std::exchange(other.m_flBitmap, 0);
        m_slBitmap = std::exchange(other.m_slBitmap, {});
        m_heads = std::exchange(other.m_heads, {});
        m_freeBlocks = std::exchange(other.m_freeBlocks, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
    }
    return *this;
}

void TlsfAllocator::Initialize(void* buffer, std::size_t size) noexcept
{
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
    if (m_capacity < kMinBlockSize || MapInsert(m_capacity).fl >= kFLCount)
    {
        GMEM_ASSERT(m_capacity < kMinBlockSize, "TlsfAllocator が扱える大きさを超えています");
        m_capacity = 0;
    }
    Reset();
}

void TlsfAllocator::Reset() noexcept
{
    m_flBitmap = 0;
    m_slBitmap = {};
    m_heads = {};
    m_freeBlocks = 0;
    m_freeBytes = 0;
    m_usedBlocks = 0;
    if (m_capacity != 0)
    {
        InsertFreeBlock(m_begin, m_capacity);
    }
}

//------------------------------------------------------------------------------
// 分類されたリストとビットマップ
//------------------------------------------------------------------------------

void TlsfAllocator::InsertFreeBlock(std::byte* block, std::size_t size) noexcept
{
    const auto [fl, sl] = MapInsert(size);
    WriteBoundaryTags(block, size, kFreeTag);

    FreeNode*& head = m_heads[fl][sl];
    auto* node = ::new (block + kHeaderSize) FreeNode{head, nullptr};
    if (head != nullptr)
    {
        head->prev = node;
    }
    head = node;

    // リストが空でなくなったことをビットマップに記録する
    m_flBitmap |= std::uint64_t{1} << fl;
    m_slBitmap[fl] |= 1u << sl;
    ++m_freeBlocks;
    m_freeBytes += size;
}

void TlsfAllocator::RemoveFreeBlock(std::byte* block, std::size_t size) noexcept
{
    const auto [fl, sl] = MapInsert(size);
    FreeNode* node = NodeAt(block);

    if (node->prev != nullptr)
    {
        node->prev->next = node->next;
    }
    else
    {
        m_heads[fl][sl] = node->next;
    }
    if (node->next != nullptr)
    {
        node->next->prev = node->prev;
    }

    // リストが空になったら、ビットマップのビットを下ろす
    if (m_heads[fl][sl] == nullptr)
    {
        m_slBitmap[fl] &= ~(1u << sl);
        if (m_slBitmap[fl] == 0)
        {
            m_flBitmap &= ~(std::uint64_t{1} << fl);
        }
    }
    --m_freeBlocks;
    m_freeBytes -= size;
}

std::byte* TlsfAllocator::FindFreeBlock(std::size_t size) noexcept
{
    auto [fl, sl] = MapSearch(size);
    if (fl >= kFLCount)
    {
        return nullptr;
    }

    // 1. 同じ第1段階の中で、sl 以上の空でないリストを探す
    std::uint32_t slMap = m_slBitmap[fl] & (~0u << sl);
    if (slMap == 0)
    {
        // 2. なければ、fl より大きい第1段階の中で、空でないものを探す
        const std::uint64_t flMap = m_flBitmap & (~std::uint64_t{0} << (fl + 1));
        if (flMap == 0)
        {
            return nullptr; // 十分な大きさの空きブロックがない
        }
        fl = static_cast<std::uint32_t>(std::countr_zero(flMap));
        slMap = m_slBitmap[fl];
    }
    sl = static_cast<std::uint32_t>(std::countr_zero(slMap));

    // そのリストの先頭のブロックを使う。どのブロックも要求以上の大きさなので、探す必要はない
    return BlockOf(m_heads[fl][sl]);
}

//------------------------------------------------------------------------------
// 確保と解放（流れは第12章と同じ。探す処理だけが O(1) になっている）
//------------------------------------------------------------------------------

void* TlsfAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0 || size > m_capacity || alignment > m_capacity)
    {
        return nullptr;
    }

    const bool overAligned = alignment > kGranularity;
    const std::size_t payloadSize = overAligned ? size + alignment : size;
    if (payloadSize > m_capacity)
    {
        return nullptr;
    }
    const std::size_t blockSize =
        std::max(AlignUp(kHeaderSize + payloadSize + kFooterSize, kGranularity), kMinBlockSize);

    std::byte* block = FindFreeBlock(blockSize);
    if (block == nullptr)
    {
        return nullptr;
    }

    std::size_t foundSize = HeaderAt(block)->size;
    RemoveFreeBlock(block, foundSize);

    if (foundSize - blockSize >= kMinBlockSize)
    {
        InsertFreeBlock(block + blockSize, foundSize - blockSize);
        foundSize = blockSize;
    }

    WriteBoundaryTags(block, foundSize, kUsedTag);
    ++m_usedBlocks;

    std::byte* payload = block + kHeaderSize;
    if (overAligned)
    {
        std::byte* aligned = AlignUp(payload + kHeaderSize, alignment);
        ::new (aligned - kHeaderSize) BlockHeader{static_cast<std::size_t>(aligned - payload), kRedirectTag};
        payload = aligned;
    }
    DebugFill(payload, size, kAllocatedFill);
    return payload;
}

void TlsfAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");

    auto* payload = static_cast<std::byte*>(ptr);
    BlockHeader* header = HeaderAt(payload - kHeaderSize);
    if (header->tag == kRedirectTag)
    {
        payload -= header->size;
        header = HeaderAt(payload - kHeaderSize);
    }
    if (header->tag != kUsedTag) [[unlikely]]
    {
        GMEM_ASSERT(false, "二重解放か、ヘッダが壊れています");
        return;
    }

    std::byte* block = payload - kHeaderSize;
    std::size_t size = header->size;
    DebugFill(payload, size - kHeaderSize - kFooterSize, kFreedFill);
    --m_usedBlocks;

    std::byte* next = block + size;
    if (next < m_begin + m_capacity && HeaderAt(next)->tag == kFreeTag)
    {
        const std::size_t nextSize = HeaderAt(next)->size;
        RemoveFreeBlock(next, nextSize);
        size += nextSize;
    }

    if (block > m_begin)
    {
        const std::size_t previousSize = FooterOf(block);
        std::byte* previous = block - previousSize;
        if (HeaderAt(previous)->tag == kFreeTag)
        {
            RemoveFreeBlock(previous, previousSize);
            block = previous;
            size += previousSize;
        }
    }

    InsertFreeBlock(block, size);
}

//------------------------------------------------------------------------------
// 集計と検証
//------------------------------------------------------------------------------

FreeListStats TlsfAllocator::GetStats() const noexcept
{
    FreeListStats stats;
    stats.usedBlocks = m_usedBlocks;
    stats.freeBlocks = m_freeBlocks;
    stats.freeBytes = m_freeBytes;
    stats.usedBytes = m_capacity - m_freeBytes;

    // 最大の空きブロックは、空でない最も大きな第1段階のリストの中にある
    if (m_flBitmap != 0)
    {
        const auto fl = static_cast<std::uint32_t>(std::bit_width(m_flBitmap) - 1);
        for (std::uint32_t sl = 0; sl < kSLCount; ++sl)
        {
            for (const FreeNode* node = m_heads[fl][sl]; node != nullptr; node = node->next)
            {
                stats.largestFreeBlock = std::max(stats.largestFreeBlock, HeaderAt(BlockOf(node))->size);
            }
        }
    }
    return stats;
}

void TlsfAllocator::VisitBlocks(BlockVisitor visitor, void* context) const noexcept
{
    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
    {
        const BlockHeader* header = HeaderAt(block);
        visitor(context, static_cast<std::size_t>(block - m_begin), header->size, header->tag == kUsedTag);
        block += header->size;
    }
}

bool TlsfAllocator::Validate() const noexcept
{
    // 1. 先頭から順にすべてのブロックをたどる
    std::size_t freeBlocks = 0;
    std::size_t freeBytes = 0;
    std::size_t usedBlocks = 0;
    bool previousWasFree = false;
    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
    {
        const BlockHeader* header = HeaderAt(block);
        const std::size_t size = header->size;
        if (size < kMinBlockSize || !IsAligned(size, kGranularity) ||
            size > static_cast<std::size_t>(m_begin + m_capacity - block) || FooterOf(block + size) != size)
        {
            return false;
        }
        if (header->tag == kFreeTag)
        {
            if (previousWasFree)
            {
                return false;
            }
            ++freeBlocks;
            freeBytes += size;
            previousWasFree = true;
        }
        else if (header->tag == kUsedTag)
        {
            ++usedBlocks;
            previousWasFree = false;
        }
        else
        {
            return false;
        }
        block += size;
    }

    // 2. すべてのリストをたどり、ブロックが正しいリストにあり、ビットマップと一致するか確かめる
    std::size_t listed = 0;
    for (std::uint32_t fl = 0; fl < kFLCount; ++fl)
    {
        const bool flBit = (m_flBitmap >> fl) & 1;
        if (flBit != (m_slBitmap[fl] != 0))
        {
            return false;
        }
        for (std::uint32_t sl = 0; sl < kSLCount; ++sl)
        {
            const bool slBit = (m_slBitmap[fl] >> sl) & 1;
            if (slBit != (m_heads[fl][sl] != nullptr))
            {
                return false;
            }
            const FreeNode* previous = nullptr;
            for (const FreeNode* node = m_heads[fl][sl]; node != nullptr; node = node->next)
            {
                const BlockHeader* header = HeaderAt(BlockOf(node));
                const ListIndex index = MapInsert(header->size);
                if (node->prev != previous || header->tag != kFreeTag || index.fl != fl || index.sl != sl)
                {
                    return false;
                }
                previous = node;
                ++listed;
            }
        }
    }

    return listed == freeBlocks && freeBlocks == m_freeBlocks && freeBytes == m_freeBytes &&
           usedBlocks == m_usedBlocks;
}

} // namespace gmem
