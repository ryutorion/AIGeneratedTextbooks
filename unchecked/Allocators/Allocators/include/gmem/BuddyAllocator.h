#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// BuddyAllocator
//   [0, Capacity()) の「オフセット」を、2 のべき乗の大きさのブロックに分けて管理するアロケータ。
//   - ブロックの大きさは minBlockSize × 2^order。要求は 2 のべき乗に切り上げる
//   - 大きなブロックを半分ずつに分割し、解放したら「相方」（バディ）と再び結合する
//   - 確保も解放も O(log n)（分割と結合の回数は order の数まで）
//   管理情報はすべて別の領域（サイドテーブル）に置き、管理するメモリには一切触れない。
//   そのため、GPU のメモリやファイルの中の領域など、CPU から直接触れない資源も管理できる。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class BuddyAllocator
{
public:
    static constexpr std::uint64_t kInvalidOffset = ~std::uint64_t{0};
    static constexpr std::uint32_t kMaxOrderCount = 32;

    // capacity と minBlockSize に必要なサイドテーブルの大きさ（バイト）
    [[nodiscard]] static std::size_t MetadataSize(std::size_t capacity, std::size_t minBlockSize) noexcept;

    BuddyAllocator() noexcept = default;

    // capacity バイトのオフセットを管理する。capacity は minBlockSize × 2 のべき乗に切り下げる。
    // minBlockSize は 2 のべき乗。metadata は MetadataSize() バイト以上で、アロケータより長く生きること
    BuddyAllocator(std::size_t capacity, std::size_t minBlockSize, void* metadata, std::size_t metadataSize) noexcept;

    BuddyAllocator(BuddyAllocator&& other) noexcept;
    BuddyAllocator& operator=(BuddyAllocator&& other) noexcept;
    BuddyAllocator(const BuddyAllocator&) = delete;
    BuddyAllocator& operator=(const BuddyAllocator&) = delete;

    // size バイト以上で、オフセットが alignment の倍数のブロックを確保する。失敗したら kInvalidOffset
    [[nodiscard]] std::uint64_t AllocateOffset(std::size_t size, std::size_t alignment = 1) noexcept;

    // AllocateOffset が返したオフセットのブロックを解放する
    void DeallocateOffset(std::uint64_t offset) noexcept;

    // 確保中のブロックの、実際の大きさ（要求を 2 のべき乗に切り上げたもの）。確保中でなければ 0
    [[nodiscard]] std::size_t BlockSizeOf(std::uint64_t offset) const noexcept;

    void Reset() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_minBlockSize << m_maxOrder;
    }

    [[nodiscard]] std::size_t MinBlockSize() const noexcept
    {
        return m_minBlockSize;
    }

    [[nodiscard]] std::size_t FreeBytes() const noexcept
    {
        return m_freeBytes;
    }

    // 最も大きい空きブロックの大きさ。O(1)
    [[nodiscard]] std::size_t LargestFreeBlock() const noexcept
    {
        return m_nonEmptyOrders == 0 ? 0 : m_minBlockSize << (std::bit_width(m_nonEmptyOrders) - 1);
    }

    // order の空きブロックの数（テストと統計用）。O(その数)
    [[nodiscard]] std::size_t FreeBlockCount(std::uint32_t order) const noexcept;

    // 内部の構造が正しいかを確かめる（テスト用）
    [[nodiscard]] bool Validate() const noexcept;

    // size バイトを入れるのに必要なブロックの order
    [[nodiscard]] std::uint32_t OrderFor(std::size_t size) const noexcept
    {
        const std::size_t blocks = (size + m_minBlockSize - 1) / m_minBlockSize;
        return blocks <= 1 ? 0u : static_cast<std::uint32_t>(std::bit_width(blocks - 1));
    }

private:
    static constexpr std::uint32_t kNil = 0xFFFF'FFFF;
    static constexpr std::uint8_t kNotStart = 0;    // ブロックの先頭ではない
    static constexpr std::uint8_t kUsedFlag = 0x80; // 確保中のブロックの先頭（下位ビットが order）
    // 空きブロックの先頭は order + 1（1 〜 32）

    void PushFree(std::uint32_t index, std::uint32_t order) noexcept;
    void RemoveFree(std::uint32_t index, std::uint32_t order) noexcept;

    // サイドテーブル：最小ブロックごとに、状態（1 バイト）と空きリストのつなぎ（4 バイト × 2）
    std::uint8_t* m_state = nullptr;
    std::uint32_t* m_next = nullptr;
    std::uint32_t* m_prev = nullptr;

    std::size_t m_minBlockSize = 0;
    std::uint32_t m_maxOrder = 0;      // 全体が1つのブロックのときの order
    std::uint32_t m_nonEmptyOrders = 0; // ビット order：その order の空きリストが空でない
    std::uint32_t m_heads[kMaxOrderCount + 1]{};
    std::size_t m_freeBytes = 0;
};

//------------------------------------------------------------------------------
// BuddyHeap
//   BuddyAllocator のオフセットを、実際のメモリのポインタに変換するアロケータ（Allocator concept を満たす）。
//   ブロックの先頭は、ブロックの大きさ（とメモリの先頭のアライメント）の倍数にそろう。
//------------------------------------------------------------------------------

class BuddyHeap
{
public:
    BuddyHeap() noexcept = default;

    // memory を管理する。metadata は BuddyAllocator::MetadataSize(size, minBlockSize) バイト以上
    BuddyHeap(void* memory, std::size_t size, std::size_t minBlockSize, void* metadata,
              std::size_t metadataSize) noexcept
        : m_base(static_cast<std::byte*>(memory)), m_buddy(size, minBlockSize, metadata, metadataSize)
    {
    }

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        // ブロックの先頭のアドレスがそろうのは、メモリの先頭のアライメントまで
        GMEM_ASSERT(IsAligned(m_base, std::min(alignment, m_buddy.Capacity())) || size == 0,
                    "メモリの先頭のアライメントより大きいアライメントには対応できません");
        if (size == 0)
        {
            return nullptr;
        }
        const std::uint64_t offset = m_buddy.AllocateOffset(size, alignment);
        if (offset == BuddyAllocator::kInvalidOffset)
        {
            return nullptr;
        }
        void* ptr = m_base + offset;
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");
        const auto offset = static_cast<std::uint64_t>(static_cast<std::byte*>(ptr) - m_base);
        DebugFill(ptr, m_buddy.BlockSizeOf(offset), kFreedFill);
        m_buddy.DeallocateOffset(offset);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_buddy.Capacity());
    }

    void Reset() noexcept
    {
        m_buddy.Reset();
    }

    [[nodiscard]] BuddyAllocator& Buddy() noexcept
    {
        return m_buddy;
    }

    [[nodiscard]] const BuddyAllocator& Buddy() const noexcept
    {
        return m_buddy;
    }

private:
    std::byte* m_base = nullptr;
    BuddyAllocator m_buddy;
};

} // namespace gmem
