#pragma once

#include "gmem/Alignment.h"
#include "gmem/AsanSupport.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// PoolAllocator
//   同じ大きさのブロック（固定長）だけを扱うアロケータ。
//   - 確保：空きブロックのリスト（フリーリスト）の先頭を取り出す。O(1)
//   - 解放：ブロックをフリーリストの先頭に戻す。O(1)。順番は自由
//   - 断片化：起きない（すべてのブロックが同じ大きさなので、どの空きでも使える）
//   フリーリストのつなぎ（次の空きブロックへのポインタ）は、空きブロックの中に埋め込む。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class PoolAllocator
{
public:
    // blockSize と blockAlignment から、実際のブロックの大きさを計算する。
    // 空きブロックにポインタを埋め込むので、ポインタの大きさとアライメント以上にする
    [[nodiscard]] static constexpr std::size_t ComputeBlockSize(std::size_t blockSize,
                                                                std::size_t blockAlignment) noexcept
    {
        const std::size_t alignment = std::max(blockAlignment, alignof(void*));
        return AlignUp(std::max(blockSize, sizeof(void*)), alignment);
    }

    PoolAllocator() noexcept = default;

    // buffer を blockSize バイトのブロックに分けて使う。バッファはアロケータより長く生きること
    PoolAllocator(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                  std::size_t blockAlignment = kDefaultAlignment) noexcept;

    // 領域を blockSize バイトのブロックに分けて使う。OnDemand の領域なら、使った分だけコミットする
    PoolAllocator(ArenaRegion& region, std::size_t blockSize, std::size_t blockAlignment = kDefaultAlignment) noexcept;

    PoolAllocator(PoolAllocator&& other) noexcept;
    PoolAllocator& operator=(PoolAllocator&& other) noexcept;
    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;

    ~PoolAllocator()
    {
        GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset); // 毒を残したまま壊さない
    }

    // Allocator concept のための確保。size と alignment がブロックに収まらなければアサートに失敗し、nullptr を返す
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    // ブロックを1つ確保する。空きがなければ nullptr
    [[nodiscard]] void* AllocateBlock() noexcept
    {
        void* block = nullptr;
        if (m_freeList != nullptr)
        {
            // 1. 解放されたブロックがあれば、それを使う（つなぎを読む前に、毒を抜く）
            block = m_freeList;
            GMEM_ASAN_UNPOISON(block, m_blockSize);
            m_freeList = ReadNext(block);
        }
        else if (m_untouchedOffset < m_capacity)
        {
            // 2. まだ一度も使っていないブロックを、先頭から順に切り出す
            const std::size_t end = m_untouchedOffset + m_blockSize;
            if (end > m_committed && !CommitUpTo(end)) [[unlikely]]
            {
                return nullptr;
            }
            block = m_begin + m_untouchedOffset;
            m_untouchedOffset = end;
            GMEM_ASAN_UNPOISON(block, m_blockSize); // Reset の後なら毒が入っている
        }
        else [[unlikely]]
        {
            return nullptr; // 空きがない
        }

        ++m_usedBlocks;
        m_peakUsedBlocks = std::max(m_peakUsedBlocks, m_usedBlocks);
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(IsBlockPointer(ptr), "このプールのブロックの先頭ではありません");
        GMEM_ASSERT(m_usedBlocks > 0, "解放の回数が確保の回数より多くなっています");

        DebugFill(ptr, m_blockSize, kFreedFill);
        WriteNext(ptr, m_freeList); // 空きブロックの中に「次の空きブロック」を書き込む
        GMEM_ASAN_POISON(ptr, m_blockSize); // 解放したブロックへのアクセスを検出する
        m_freeList = ptr;
        --m_usedBlocks;
    }

    // ptr が、このプールのブロックの範囲にあれば true（使用中かどうかは問わない）
    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_untouchedOffset);
    }

    // ptr が、このプールのブロックの先頭を指していれば true
    [[nodiscard]] bool IsBlockPointer(const void* ptr) const noexcept
    {
        return Owns(ptr) && static_cast<std::size_t>(PtrDiff(ptr, m_begin)) % m_blockSize == 0;
    }

    // すべてのブロックを空きに戻す。コミットしたメモリはそのまま残す
    void Reset() noexcept;

    [[nodiscard]] std::size_t BlockSize() const noexcept
    {
        return m_blockSize;
    }

    [[nodiscard]] std::size_t BlockAlignment() const noexcept
    {
        return m_blockAlignment;
    }

    // 確保できるブロックの総数
    [[nodiscard]] std::size_t BlockCount() const noexcept
    {
        return m_blockSize == 0 ? 0 : m_capacity / m_blockSize;
    }

    [[nodiscard]] std::size_t UsedBlocks() const noexcept
    {
        return m_usedBlocks;
    }

    [[nodiscard]] std::size_t PeakUsedBlocks() const noexcept
    {
        return m_peakUsedBlocks;
    }

private:
    // 空きブロックの先頭に埋め込んだポインタを読み書きする。
    // 空きブロックにはオブジェクトがないので、memcpy でバイト列としてコピーする（最適化で mov 1 つになる）
    static void* ReadNext(const void* block) noexcept
    {
        void* next = nullptr;
        std::memcpy(&next, block, sizeof(next));
        return next;
    }

    static void WriteNext(void* block, void* next) noexcept
    {
        std::memcpy(block, &next, sizeof(next));
    }

    GMEM_NOINLINE bool CommitUpTo(std::size_t offset) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;        // ブロックに使えるバイト数（blockSize の倍数）
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    void* m_freeList = nullptr;        // 解放されたブロックのリストの先頭
    std::size_t m_untouchedOffset = 0; // まだ一度も使っていないブロックの先頭
    std::size_t m_committed = 0;
    std::size_t m_usedBlocks = 0;
    std::size_t m_peakUsedBlocks = 0;
    ArenaRegion* m_region = nullptr;
};

} // namespace gmem
