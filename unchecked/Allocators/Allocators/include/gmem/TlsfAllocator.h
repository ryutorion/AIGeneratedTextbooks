#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"
#include "gmem/FreeListAllocator.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// TlsfAllocator（Two-Level Segregated Fit）
//   空きブロックを大きさで 2 段階に分類したリストで管理し、確保も解放も O(1) で行う汎用のアロケータ。
//   - 第1段階（FL）：大きさの 2 のべき乗の範囲（[256, 512), [512, 1024), ...）
//   - 第2段階（SL）：その範囲をさらに 16 等分
//   空でないリストをビットマップで記録し、<bit> の countr_zero で「十分な大きさのリスト」を一発で見つける。
//   ブロックの構造（ヘッダ・フッタ・転送用ヘッダ）は第12章の FreeListAllocator と同じ。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class TlsfAllocator
{
public:
    static constexpr std::size_t kHeaderSize = 16;
    static constexpr std::size_t kFooterSize = 8;
    static constexpr std::size_t kGranularity = 16;
    static constexpr std::size_t kMinBlockSize = 48;

    static constexpr std::uint32_t kSLLog2 = 4;                    // 第2段階の分割数の log2
    static constexpr std::uint32_t kSLCount = 1u << kSLLog2;        // 第2段階の分割数（16）
    static constexpr std::size_t kSmallLimit = kSLCount * kGranularity; // これ未満は 16 バイト刻みのリスト（256）
    static constexpr auto kFLShift = static_cast<std::uint32_t>(std::bit_width(kSmallLimit) - 1); // log2(256) = 8
    static constexpr std::uint32_t kFLCount = 32;                   // 第1段階のリストの数

    // ブロックの大きさから、そのブロックを入れるリストの番号 (fl, sl) を求める（切り捨て）
    struct ListIndex
    {
        std::uint32_t fl;
        std::uint32_t sl;
    };

    [[nodiscard]] static constexpr ListIndex MapInsert(std::size_t size) noexcept
    {
        if (size < kSmallLimit)
        {
            return {0, static_cast<std::uint32_t>(size / kGranularity)};
        }
        const auto log2 = static_cast<std::uint32_t>(std::bit_width(size) - 1); // 最上位ビットの位置
        const auto sl = static_cast<std::uint32_t>(size >> (log2 - kSLLog2)) - kSLCount;
        return {log2 - kFLShift + 1, sl};
    }

    // 確保の要求から、探し始めるリストの番号を求める（切り上げ）。
    // そのリストのどのブロックも、要求以上の大きさであることが保証される
    [[nodiscard]] static constexpr ListIndex MapSearch(std::size_t size) noexcept
    {
        if (size >= kSmallLimit)
        {
            const auto log2 = static_cast<std::uint32_t>(std::bit_width(size) - 1);
            size += (std::size_t{1} << (log2 - kSLLog2)) - 1; // 次のリストの境目まで切り上げる
        }
        return MapInsert(size);
    }

    TlsfAllocator() noexcept;
    TlsfAllocator(void* buffer, std::size_t size) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit TlsfAllocator(ArenaRegion& region) noexcept;

    TlsfAllocator(TlsfAllocator&& other) noexcept;
    TlsfAllocator& operator=(TlsfAllocator&& other) noexcept;
    TlsfAllocator(const TlsfAllocator&) = delete;
    TlsfAllocator& operator=(const TlsfAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_capacity);
    }

    void Reset() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 状態の集計（FreeListAllocator と同じ形式）。空きブロックの数に比例する時間がかかる
    [[nodiscard]] FreeListStats GetStats() const noexcept;

    // 先頭から順に、すべてのブロックについて visitor を呼ぶ。ブロックの数に比例する時間がかかる
    void VisitBlocks(BlockVisitor visitor, void* context) const noexcept;

    // 内部の構造（ブロックの並び、リスト、ビットマップ）が正しいかを確かめる（テスト用）
    [[nodiscard]] bool Validate() const noexcept;

private:
    using FreeNode = detail::FreeListNode;

    void Initialize(void* buffer, std::size_t size) noexcept;
    void InsertFreeBlock(std::byte* block, std::size_t size) noexcept;
    void RemoveFreeBlock(std::byte* block, std::size_t size) noexcept;
    [[nodiscard]] std::byte* FindFreeBlock(std::size_t size) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::uint64_t m_flBitmap = 0;                         // ビット fl：第1段階 fl に空でないリストがある
    std::array<std::uint32_t, kFLCount> m_slBitmap{};     // ビット sl：リスト (fl, sl) が空でない
    std::array<std::array<FreeNode*, kSLCount>, kFLCount> m_heads{}; // 各リストの先頭
    std::size_t m_freeBlocks = 0;
    std::size_t m_freeBytes = 0;
    std::size_t m_usedBlocks = 0;
};

} // namespace gmem
