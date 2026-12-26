#include "gmem/FreeListAllocator.h"

#include "gmem/MemoryArena.h"

#include "BoundaryTagBlock.h"

#include <algorithm>
#include <new>
#include <utility>

namespace gmem {

// ブロックの形式（ヘッダ・フッタ・転送用ヘッダ）は BoundaryTagBlock.h を参照
using namespace detail;

namespace {

constexpr std::size_t kHeaderSize = FreeListAllocator::kHeaderSize;
constexpr std::size_t kFooterSize = FreeListAllocator::kFooterSize;
static_assert(kHeaderSize == kBlockHeaderSize && kFooterSize == kBlockFooterSize);
static_assert(sizeof(FreeListNode) + kHeaderSize + kFooterSize <= FreeListAllocator::kMinBlockSize);

} // namespace

FreeListAllocator::FreeListAllocator(void* buffer, std::size_t size, FitPolicy policy) noexcept : m_policy(policy)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    Initialize(buffer, size);
}

FreeListAllocator::FreeListAllocator(ArenaRegion& region, FitPolicy policy) noexcept : m_policy(policy)
{
    // コミットしていないメモリにヘッダを書くとアクセス違反になるので、書き込む前に確かめる
    const bool committed = region.CommittedSize() == region.Size();
    GMEM_ASSERT(committed, "FreeListAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
    Initialize(region.Base(), committed ? region.Size() : 0);
}

void FreeListAllocator::Initialize(void* buffer, std::size_t size) noexcept
{
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
    if (m_capacity < kMinBlockSize)
    {
        m_capacity = 0;
    }
    Reset();
}

FreeListAllocator::FreeListAllocator(FreeListAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_freeHead(std::exchange(other.m_freeHead, nullptr)),
      m_rover(std::exchange(other.m_rover, nullptr)),
      m_freeBlocks(std::exchange(other.m_freeBlocks, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0)),
      m_searchSteps(std::exchange(other.m_searchSteps, 0)),
      m_policy(other.m_policy)
{
}

FreeListAllocator& FreeListAllocator::operator=(FreeListAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_freeHead = std::exchange(other.m_freeHead, nullptr);
        m_rover = std::exchange(other.m_rover, nullptr);
        m_freeBlocks = std::exchange(other.m_freeBlocks, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
        m_searchSteps = std::exchange(other.m_searchSteps, 0);
        m_policy = other.m_policy;
    }
    return *this;
}

void FreeListAllocator::Reset() noexcept
{
    m_freeHead = nullptr;
    m_rover = nullptr;
    m_freeBlocks = 0;
    m_freeBytes = 0;
    m_usedBlocks = 0;
    if (m_capacity != 0)
    {
        InsertFreeBlock(m_begin, m_capacity); // 全体を1つの空きブロックにする
    }
}

//------------------------------------------------------------------------------
// 空きブロックのリスト（双方向リスト。新しい空きは先頭に入れる）
//------------------------------------------------------------------------------

void FreeListAllocator::InsertFreeBlock(std::byte* block, std::size_t size) noexcept
{
    WriteBoundaryTags(block, size, kFreeTag);
    auto* node = ::new (block + kHeaderSize) FreeNode{m_freeHead, nullptr};
    if (m_freeHead != nullptr)
    {
        m_freeHead->prev = node;
    }
    m_freeHead = node;
    ++m_freeBlocks;
    m_freeBytes += size;
}

void FreeListAllocator::RemoveFreeBlock(FreeNode* node) noexcept
{
    if (node->prev != nullptr)
    {
        node->prev->next = node->next;
    }
    else
    {
        m_freeHead = node->next;
    }
    if (node->next != nullptr)
    {
        node->next->prev = node->prev;
    }
    if (m_rover == node)
    {
        m_rover = node->next; // 次に探し始める場所が消えるので、1つ先に進めておく
    }
    --m_freeBlocks;
    m_freeBytes -= HeaderAt(BlockOf(node))->size;
}

FreeListAllocator::FreeNode* FreeListAllocator::FindFreeBlock(std::size_t blockSize) noexcept
{
    switch (m_policy)
    {
    case FitPolicy::FirstFit:
        for (FreeNode* node = m_freeHead; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                return node;
            }
        }
        return nullptr;

    case FitPolicy::NextFit:
    {
        // 前回の続きからリストの終わりまで探し、見つからなければ先頭から前回の位置まで探す
        FreeNode* start = m_rover != nullptr ? m_rover : m_freeHead;
        for (FreeNode* node = start; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                m_rover = node->next;
                return node;
            }
        }
        for (FreeNode* node = m_freeHead; node != start; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                m_rover = node->next;
                return node;
            }
        }
        return nullptr;
    }

    case FitPolicy::BestFit:
    {
        FreeNode* best = nullptr;
        std::size_t bestSize = 0;
        for (FreeNode* node = m_freeHead; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            const std::size_t size = HeaderAt(BlockOf(node))->size;
            if (size >= blockSize && (best == nullptr || size < bestSize))
            {
                best = node;
                bestSize = size;
                if (size == blockSize)
                {
                    break; // ぴったりの大きさより良いものはない
                }
            }
        }
        return best;
    }
    }
    GMEM_UNREACHABLE();
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

void* FreeListAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0 || size > m_capacity || alignment > m_capacity)
    {
        return nullptr;
    }

    // アライメントが 16 より大きいときは、ペイロードの中でそろえるための余裕を足す
    const bool overAligned = alignment > kGranularity;
    const std::size_t payloadSize = overAligned ? size + alignment : size;
    if (payloadSize > m_capacity)
    {
        return nullptr;
    }
    const std::size_t blockSize =
        std::max(AlignUp(kHeaderSize + payloadSize + kFooterSize, kGranularity), kMinBlockSize);

    FreeNode* node = FindFreeBlock(blockSize);
    if (node == nullptr)
    {
        return nullptr;
    }

    std::byte* block = BlockOf(node);
    std::size_t foundSize = HeaderAt(block)->size;
    RemoveFreeBlock(node);

    // 余りが空きブロックとして使える大きさなら、切り分けてリストに戻す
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
        // 転送用のヘッダの分（16 バイト）以上あけて、そろった位置を作る
        std::byte* aligned = AlignUp(payload + kHeaderSize, alignment);
        ::new (aligned - kHeaderSize) BlockHeader{static_cast<std::size_t>(aligned - payload), kRedirectTag};
        payload = aligned;
    }
    DebugFill(payload, size, kAllocatedFill);
    return payload;
}

void FreeListAllocator::Deallocate(void* ptr) noexcept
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
        payload -= header->size; // アライメントのためにずらした位置から、本当のペイロードに戻る
        header = HeaderAt(payload - kHeaderSize);
    }
    if (header->tag != kUsedTag) [[unlikely]]
    {
        // 二重解放か、ヘッダが壊れている。リストを壊さないように何もしない
        GMEM_ASSERT(false, "二重解放か、ヘッダが壊れています");
        return;
    }

    std::byte* block = payload - kHeaderSize;
    std::size_t size = header->size;
    DebugFill(payload, size - kHeaderSize - kFooterSize, kFreedFill);
    --m_usedBlocks;

    // 後ろのブロックが空きなら結合する
    std::byte* next = block + size;
    if (next < m_begin + m_capacity && HeaderAt(next)->tag == kFreeTag)
    {
        const std::size_t nextSize = HeaderAt(next)->size;
        RemoveFreeBlock(NodeAt(next));
        size += nextSize;
    }

    // 前のブロックが空きなら結合する。前のブロックの大きさは、直前のフッタから分かる
    if (block > m_begin)
    {
        const std::size_t previousSize = FooterOf(block);
        std::byte* previous = block - previousSize;
        if (HeaderAt(previous)->tag == kFreeTag)
        {
            RemoveFreeBlock(NodeAt(previous));
            block = previous;
            size += previousSize;
        }
    }

    InsertFreeBlock(block, size);
}

//------------------------------------------------------------------------------
// 集計と検証
//------------------------------------------------------------------------------

FreeListStats FreeListAllocator::GetStats() const noexcept
{
    FreeListStats stats;
    stats.usedBlocks = m_usedBlocks;
    stats.freeBlocks = m_freeBlocks;
    stats.freeBytes = m_freeBytes;
    stats.usedBytes = m_capacity - m_freeBytes;
    for (const FreeNode* node = m_freeHead; node != nullptr; node = node->next)
    {
        const std::size_t size = HeaderAt(BlockOf(node))->size;
        stats.largestFreeBlock = std::max(stats.largestFreeBlock, size);
    }
    return stats;
}

void FreeListAllocator::VisitBlocks(BlockVisitor visitor, void* context) const noexcept
{
    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
    {
        const BlockHeader* header = HeaderAt(block);
        visitor(context, static_cast<std::size_t>(block - m_begin), header->size, header->tag == kUsedTag);
        block += header->size;
    }
}

bool FreeListAllocator::Validate() const noexcept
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
            size > static_cast<std::size_t>(m_begin + m_capacity - block))
        {
            return false; // 大きさがおかしい
        }
        if (FooterOf(block + size) != size)
        {
            return false; // ヘッダとフッタが一致しない
        }
        if (header->tag == kFreeTag)
        {
            if (previousWasFree)
            {
                return false; // 隣り合う空きブロックが結合されていない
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
            return false; // 知らない状態
        }
        block += size;
    }

    // 2. 空きブロックのリストをたどり、数と大きさとつなぎが一致するか確かめる
    std::size_t listed = 0;
    const FreeNode* previous = nullptr;
    for (const FreeNode* node = m_freeHead; node != nullptr; node = node->next)
    {
        if (node->prev != previous || HeaderAt(BlockOf(node))->tag != kFreeTag)
        {
            return false;
        }
        previous = node;
        ++listed;
    }

    return listed == freeBlocks && freeBlocks == m_freeBlocks && freeBytes == m_freeBytes &&
           usedBlocks == m_usedBlocks;
}

} // namespace gmem
