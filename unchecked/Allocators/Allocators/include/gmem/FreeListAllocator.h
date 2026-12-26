#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

namespace detail {
struct FreeListNode; // 空きブロックのリストのつなぎ（FreeListAllocator.cpp で定義する）
} // namespace detail

// 空きブロックの探し方
enum class FitPolicy : std::uint8_t
{
    FirstFit, // リストの先頭から探し、最初に見つかった十分な大きさのブロックを使う
    NextFit,  // 前回見つけた場所の続きから探す
    BestFit,  // すべて調べ、十分な大きさのうち最も小さいブロックを使う
};

// FreeListAllocator の状態の集計
struct FreeListStats
{
    std::size_t usedBlocks = 0;
    std::size_t freeBlocks = 0;
    std::size_t usedBytes = 0;        // 使用中のブロックの合計（ヘッダなどを含む）
    std::size_t freeBytes = 0;        // 空きブロックの合計
    std::size_t largestFreeBlock = 0; // 最も大きい空きブロック

    // 外部断片化の度合い。0 なら空きが1つにまとまっている。1 に近いほど細切れ
    [[nodiscard]] double Fragmentation() const noexcept
    {
        return freeBytes == 0 ? 0.0
                              : 1.0 - static_cast<double>(largestFreeBlock) / static_cast<double>(freeBytes);
    }
};

// ブロックを1つずつ知らせる関数（VisitBlocks で使う。第27章のメモリマップ用）。
// offset は管理している領域の先頭からのバイト数、size はヘッダなどを含むブロック全体の大きさ
using BlockVisitor = void (*)(void* context, std::size_t offset, std::size_t size, bool used);

//------------------------------------------------------------------------------
// FreeListAllocator
//   大きさのばらばらなブロックを、任意の順番で確保・解放できる汎用のアロケータ。
//   - 確保：空きブロックのリストから十分な大きさのブロックを探し、余りを切り分ける。O(空きブロックの数)
//   - 解放：隣の空きブロックと結合してから、リストに戻す。O(1)
//   - 断片化：起きる。隣どうしの空きを結合して和らげる
//   ブロックの前後にヘッダとフッタ（境界タグ）を置く。スレッドセーフではない。
//------------------------------------------------------------------------------

class FreeListAllocator
{
public:
    static constexpr std::size_t kHeaderSize = 16;   // ブロックの大きさと状態
    static constexpr std::size_t kFooterSize = 8;    // ブロックの大きさ（境界タグ）
    static constexpr std::size_t kGranularity = 16;  // ブロックの大きさと位置の単位
    static constexpr std::size_t kMinBlockSize = 48; // ヘッダ + リストのつなぎ 2 つ + フッタ を切り上げた値

    FreeListAllocator() noexcept = default;
    FreeListAllocator(void* buffer, std::size_t size, FitPolicy policy = FitPolicy::FirstFit) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit FreeListAllocator(ArenaRegion& region, FitPolicy policy = FitPolicy::FirstFit) noexcept;

    FreeListAllocator(FreeListAllocator&& other) noexcept;
    FreeListAllocator& operator=(FreeListAllocator&& other) noexcept;
    FreeListAllocator(const FreeListAllocator&) = delete;
    FreeListAllocator& operator=(const FreeListAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_capacity);
    }

    // すべてを解放し、1つの大きな空きブロックに戻す
    void Reset() noexcept;

    [[nodiscard]] FitPolicy Policy() const noexcept
    {
        return m_policy;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 状態を集計する。空きブロックの数に比例する時間がかかる
    [[nodiscard]] FreeListStats GetStats() const noexcept;

    // 内部の構造が正しいかを、すべてのブロックをたどって確かめる（テストとデバッグ用）
    [[nodiscard]] bool Validate() const noexcept;

    // 先頭から順に、すべてのブロックについて visitor を呼ぶ。ブロックの数に比例する時間がかかる
    void VisitBlocks(BlockVisitor visitor, void* context) const noexcept;

    // これまでの確保で、空きブロックを何個調べたかの合計（探し方の比較に使う）
    [[nodiscard]] std::uint64_t SearchSteps() const noexcept
    {
        return m_searchSteps;
    }

private:
    using FreeNode = detail::FreeListNode;

    void Initialize(void* buffer, std::size_t size) noexcept;

    [[nodiscard]] FreeNode* FindFreeBlock(std::size_t blockSize) noexcept;
    void InsertFreeBlock(std::byte* block, std::size_t size) noexcept;
    void RemoveFreeBlock(FreeNode* node) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    FreeNode* m_freeHead = nullptr;
    FreeNode* m_rover = nullptr; // NextFit で、次に探し始める空きブロック
    std::size_t m_freeBlocks = 0;
    std::size_t m_freeBytes = 0;
    std::size_t m_usedBlocks = 0;
    std::uint64_t m_searchSteps = 0;
    FitPolicy m_policy = FitPolicy::FirstFit;
};

} // namespace gmem
