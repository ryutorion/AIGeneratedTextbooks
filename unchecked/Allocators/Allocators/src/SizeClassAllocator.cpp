#include "gmem/SizeClassAllocator.h"

#include "gmem/MemoryArena.h"

#include <cstring>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// スラブの構造（64KB、64KB 境界）
//
//   [Slab ヘッダ 64][ブロック][ブロック][ブロック] ... [端数]
//
//   空きブロックのつなぎはブロックの中に埋め込む（第11章のプールと同じ）。
//   まだ一度も使っていないブロックは、先頭から順に切り出す（遅延初期化）。
//------------------------------------------------------------------------------

struct SizeClassAllocator::Slab
{
    static constexpr std::uint32_t kMagic = 0x51AB'C1A5;

    std::uint32_t magic;
    std::uint32_t classIndex;
    std::uint32_t blockSize;
    std::uint32_t capacity;     // このスラブのブロックの数
    std::uint32_t usedBlocks;
    std::uint32_t untouched;    // まだ一度も使っていないブロックの番号の先頭
    void* freeList;             // 解放されたブロックのリスト
    Slab* prev;                 // 同じクラスの「空きのあるスラブ」のリスト
    Slab* next;
    bool inPartialList;
};

namespace {

constexpr std::size_t kSlabHeaderSize = 64;

void* ReadNext(const void* block) noexcept
{
    void* next = nullptr;
    std::memcpy(&next, block, sizeof(next));
    return next;
}

void WriteNext(void* block, void* next) noexcept
{
    std::memcpy(block, &next, sizeof(next));
}

} // namespace

SizeClassAllocator::SizeClassAllocator(ArenaRegion& smallRegion, ArenaRegion& largeRegion) noexcept
    : m_smallRegion(&smallRegion), m_large(largeRegion)
{
    static_assert(sizeof(Slab) <= kSlabHeaderSize);
    // スラブの先頭を 64KB 境界にそろえる。領域の先頭はページ境界（4KB）なので、最初の端数は使わない
    std::byte* begin = smallRegion.Base();
    m_slabBegin = AlignUp(begin, kSlabSize);
    m_slabEnd = begin + AlignDown(smallRegion.Size(), kSlabSize);
    if (m_slabBegin > m_slabEnd)
    {
        m_slabEnd = m_slabBegin;
    }
    m_slabNext = m_slabBegin;
}

//------------------------------------------------------------------------------
// スラブの出し入れ
//------------------------------------------------------------------------------

SizeClassAllocator::Slab* SizeClassAllocator::AcquireSlab(std::uint32_t classIndex) noexcept
{
    std::byte* memory = nullptr;
    if (m_freeSlabs != nullptr)
    {
        // 1. 空になって返されたスラブを使い回す
        Slab* reused = m_freeSlabs;
        m_freeSlabs = reused->next;
        --m_freeSlabCount;
        memory = reinterpret_cast<std::byte*>(reused);
    }
    else if (m_slabNext < m_slabEnd)
    {
        // 2. 領域から新しいスラブを切り出す（OnDemand の領域なら、ここでコミットされる）
        const auto end = static_cast<std::size_t>(m_slabNext + kSlabSize - m_smallRegion->Base());
        if (!m_smallRegion->EnsureCommitted(end))
        {
            return nullptr;
        }
        memory = m_slabNext;
        m_slabNext += kSlabSize;
        ++m_slabCount;
    }
    else
    {
        return nullptr;
    }

    const std::uint32_t blockSize = kClassSizes[classIndex];
    auto* slab = ::new (memory) Slab{
        .magic = Slab::kMagic,
        .classIndex = classIndex,
        .blockSize = blockSize,
        .capacity = static_cast<std::uint32_t>((kSlabSize - kSlabHeaderSize) / blockSize),
        .usedBlocks = 0,
        .untouched = 0,
        .freeList = nullptr,
        .prev = nullptr,
        .next = nullptr,
        .inPartialList = false,
    };
    ++m_classSlabs[classIndex];
    return slab;
}

void SizeClassAllocator::ReleaseSlab(Slab* slab) noexcept
{
    --m_classSlabs[slab->classIndex];
    DebugFill(slab, kSlabSize, kFreedFill);
    slab->magic = 0;
    slab->next = m_freeSlabs;
    m_freeSlabs = slab;
    ++m_freeSlabCount;
}

void SizeClassAllocator::LinkPartial(Slab* slab) noexcept
{
    Slab*& head = m_partial[slab->classIndex];
    slab->prev = nullptr;
    slab->next = head;
    if (head != nullptr)
    {
        head->prev = slab;
    }
    head = slab;
    slab->inPartialList = true;
}

void SizeClassAllocator::UnlinkPartial(Slab* slab) noexcept
{
    if (slab->prev != nullptr)
    {
        slab->prev->next = slab->next;
    }
    else
    {
        m_partial[slab->classIndex] = slab->next;
    }
    if (slab->next != nullptr)
    {
        slab->next->prev = slab->prev;
    }
    slab->inPartialList = false;
}

SizeClassAllocator::Slab* SizeClassAllocator::SlabOf(const void* ptr) const noexcept
{
    // ブロックのアドレスを 64KB に切り下げれば、スラブのヘッダの位置になる
    const auto address = AlignDown(ToAddress(ptr), kSlabSize);
    return std::launder(reinterpret_cast<Slab*>(m_slabBegin + (address - ToAddress(m_slabBegin))));
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

void* SizeClassAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0)
    {
        return nullptr;
    }
    if (size <= kMaxSmallSize && alignment <= kMaxSmallAlignment)
    {
        std::uint32_t classIndex = ClassIndexFor(size);
        if (alignment > 16)
        {
            // ブロックの位置は「スラブの先頭 + 64 + 番号 × ブロックの大きさ」なので、
            // ブロックの大きさが alignment の倍数のクラスを選べば、そろう
            while (classIndex < kClassCount && kClassSizes[classIndex] % alignment != 0)
            {
                ++classIndex;
            }
        }
        if (classIndex < kClassCount)
        {
            void* ptr = AllocateSmall(classIndex);
            if (ptr != nullptr)
            {
                DebugFill(ptr, size, kAllocatedFill);
            }
            return ptr;
        }
    }
    return m_large.Allocate(size, alignment);
}

void* SizeClassAllocator::AllocateSmall(std::uint32_t classIndex) noexcept
{
    Slab* slab = m_partial[classIndex];
    if (slab == nullptr)
    {
        slab = AcquireSlab(classIndex);
        if (slab == nullptr)
        {
            return nullptr;
        }
        LinkPartial(slab);
    }

    void* block = nullptr;
    if (slab->freeList != nullptr)
    {
        block = slab->freeList;
        slab->freeList = ReadNext(block);
    }
    else
    {
        block = reinterpret_cast<std::byte*>(slab) + kSlabHeaderSize +
                static_cast<std::size_t>(slab->untouched) * slab->blockSize;
        ++slab->untouched;
    }

    ++slab->usedBlocks;
    ++m_usedBlocks[classIndex];
    // 満杯になったスラブは、空きのあるスラブのリストから外す
    if (slab->usedBlocks == slab->capacity)
    {
        UnlinkPartial(slab);
    }
    return block;
}

void SizeClassAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    if (!IsInRange(ptr, m_slabBegin, static_cast<std::size_t>(m_slabNext - m_slabBegin)))
    {
        // スラブの範囲外なら、大きな確保（TLSF）
        m_large.Deallocate(ptr);
        return;
    }

    Slab* slab = SlabOf(ptr);
    const std::uintptr_t offset = ToAddress(ptr) - ToAddress(slab);
    if (slab->magic != Slab::kMagic || slab->usedBlocks == 0 || offset < kSlabHeaderSize ||
        (offset - kSlabHeaderSize) % slab->blockSize != 0) [[unlikely]]
    {
        // 解放してしまうとスラブのヘッダやフリーリストが壊れるので、何もしない
        GMEM_ASSERT(false, "このアロケータが確保したブロックの先頭ではないか、スラブが壊れています");
        return;
    }

    DebugFill(ptr, slab->blockSize, kFreedFill);
    WriteNext(ptr, slab->freeList);
    slab->freeList = ptr;
    --slab->usedBlocks;
    --m_usedBlocks[slab->classIndex];

    if (!slab->inPartialList)
    {
        LinkPartial(slab); // 満杯だったスラブに空きができた
    }
    // 空になったスラブは、同じクラスに他の空きのあるスラブがあれば返す。
    // 最後の1枚は残しておき、確保と解放の繰り返しでスラブを出し入れし続けるのを防ぐ
    if (slab->usedBlocks == 0 && (slab->prev != nullptr || slab->next != nullptr))
    {
        UnlinkPartial(slab);
        ReleaseSlab(slab);
    }
}

bool SizeClassAllocator::Owns(const void* ptr) const noexcept
{
    if (IsInRange(ptr, m_slabBegin, static_cast<std::size_t>(m_slabNext - m_slabBegin)))
    {
        const Slab* slab = SlabOf(ptr);
        return slab->magic == Slab::kMagic &&
               ToAddress(ptr) >= ToAddress(slab) + kSlabHeaderSize;
    }
    return m_large.Owns(ptr);
}

SizeClassAllocator::ClassStats SizeClassAllocator::GetClassStats(std::uint32_t classIndex) const noexcept
{
    return {kClassSizes[classIndex], m_usedBlocks[classIndex], m_classSlabs[classIndex]};
}

} // namespace gmem
