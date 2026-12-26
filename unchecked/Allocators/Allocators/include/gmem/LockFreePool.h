#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// LockFreePool
//   複数のスレッドから同時に確保・解放できる固定長のプール。ロックを使わず、CAS だけで動く。
//   - 空きブロックのリストは Treiber スタック（先頭を CAS で付け替える片方向リスト）
//   - ABA 問題を防ぐため、先頭は「ブロックの番号（32 ビット）＋ タグ（32 ビット）」を 64 ビットにまとめて持ち、
//     先頭を書き換えるたびにタグを増やす
//   - 次のブロックへのつなぎは、ブロックの中ではなく別の配列（サイドテーブル）に置く
//------------------------------------------------------------------------------

class LockFreePool
{
public:
    static constexpr std::uint32_t kNil = 0xFFFF'FFFF;

    // blockCount 個のブロックに必要なサイドテーブルの大きさ
    [[nodiscard]] static constexpr std::size_t MetadataSize(std::size_t blockCount) noexcept
    {
        return blockCount * sizeof(std::atomic<std::uint32_t>);
    }

    LockFreePool() noexcept = default;

    // buffer を blockSize のブロックに分けて使う。metadata は MetadataSize(ブロックの数) バイト以上
    LockFreePool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                 void* metadata, std::size_t metadataSize) noexcept;

    LockFreePool(const LockFreePool&) = delete;
    LockFreePool& operator=(const LockFreePool&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    [[nodiscard]] void* AllocateBlock() noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, static_cast<std::size_t>(m_blockCount) * m_blockSize);
    }

    [[nodiscard]] std::size_t BlockSize() const noexcept
    {
        return m_blockSize;
    }

    [[nodiscard]] std::uint32_t BlockCount() const noexcept
    {
        return m_blockCount;
    }

    // 空きブロックの数を数える。他のスレッドが使っていないときに呼ぶこと（テスト用）
    [[nodiscard]] std::uint32_t CountFreeBlocksUnsafe() const noexcept;

private:
    // 先頭：下位 32 ビットがブロックの番号、上位 32 ビットがタグ
    static constexpr std::uint64_t Pack(std::uint32_t index, std::uint32_t tag) noexcept
    {
        return (static_cast<std::uint64_t>(tag) << 32) | index;
    }
    static constexpr std::uint32_t IndexOf(std::uint64_t head) noexcept
    {
        return static_cast<std::uint32_t>(head);
    }
    static constexpr std::uint32_t TagOf(std::uint64_t head) noexcept
    {
        return static_cast<std::uint32_t>(head >> 32);
    }

    [[nodiscard]] std::byte* BlockAt(std::uint32_t index) const noexcept
    {
        return m_begin + static_cast<std::size_t>(index) * m_blockSize;
    }

    std::byte* m_begin = nullptr;
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    std::uint32_t m_blockCount = 0;
    std::atomic<std::uint32_t>* m_next = nullptr; // サイドテーブル：ブロックごとの「次の空きブロック」

    // 全スレッドが書き込む変数は、それぞれ別のキャッシュラインに置く
    alignas(kCacheLineSize) std::atomic<std::uint64_t> m_head{Pack(kNil, 0)};
    alignas(kCacheLineSize) std::atomic<std::uint32_t> m_untouched{0}; // まだ一度も使っていないブロックの先頭
};

} // namespace gmem
