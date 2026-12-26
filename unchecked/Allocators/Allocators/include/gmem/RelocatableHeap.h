#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

// RelocatableHeap のブロックを指すハンドル。generation が 0 なら何も指さない
struct HeapHandle
{
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    [[nodiscard]] constexpr bool IsNull() const noexcept
    {
        return generation == 0;
    }

    friend constexpr bool operator==(const HeapHandle&, const HeapHandle&) noexcept = default;
};

//------------------------------------------------------------------------------
// RelocatableHeap（再配置可能ヒープ）
//   ブロックをハンドルで参照するヒープ。使用中のブロックを移動して空きを詰め直せる（コンパクション）。
//   - 確保：ヒープの末尾から切り出す（リニアアロケータと同じ）。O(1)
//   - 解放：ブロックに「死んだ」印を付けるだけ。O(1)
//   - デフラグ：生きているブロックを前に詰め、ハンドルの表の位置を書き換える。
//     1回に動かすバイト数を指定して、複数のフレームに分けて進められる
//   Get で得たポインタは、次の Defragment まで有効。Pin したブロックは動かさない。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class RelocatableHeap
{
public:
    static constexpr std::size_t kAlignment = 16;  // ペイロードのアライメント
    static constexpr std::size_t kHeaderSize = 16; // ブロックのヘッダ

    RelocatableHeap() noexcept = default;

    // buffer の先頭に maxHandles 個分のハンドルの表を置き、残りをヒープとして使う
    RelocatableHeap(void* buffer, std::size_t size, std::uint32_t maxHandles) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    RelocatableHeap(ArenaRegion& region, std::uint32_t maxHandles) noexcept;

    RelocatableHeap(const RelocatableHeap&) = delete;
    RelocatableHeap& operator=(const RelocatableHeap&) = delete;

    // size バイトのブロックを確保してハンドルを返す。末尾に空きがなければ null のハンドル
    // （Defragment で空きを詰めれば、確保できるようになることがある）
    [[nodiscard]] HeapHandle Allocate(std::size_t size) noexcept;

    // ブロックを解放する。すでに解放されていれば false
    bool Free(HeapHandle handle) noexcept;

    // ブロックの先頭のポインタ。次の Defragment を呼ぶまで有効。無効なハンドルなら nullptr
    [[nodiscard]] void* Get(HeapHandle handle) const noexcept;

    [[nodiscard]] std::size_t SizeOf(HeapHandle handle) const noexcept;

    [[nodiscard]] bool IsValid(HeapHandle handle) const noexcept
    {
        return Get(handle) != nullptr;
    }

    // Pin している間、そのブロックは Defragment で動かない（ポインタを長く使いたいとき）。入れ子にできる
    void Pin(HeapHandle handle) noexcept;
    void Unpin(HeapHandle handle) noexcept;

    // 生きているブロックを最大 maxBytesToMove バイトまで動かして、空きを詰める。
    // 途中で終わったら、次の呼び出しで続きから進める。戻り値は実際に動かしたバイト数
    std::size_t Defragment(std::size_t maxBytesToMove) noexcept;

    // 最後まで詰める
    void DefragmentAll() noexcept;

    [[nodiscard]] bool IsDefragmenting() const noexcept
    {
        return m_defragmenting;
    }

    // 生きているブロックの合計（ヘッダを含む）
    [[nodiscard]] std::size_t LiveBytes() const noexcept
    {
        return m_liveBytes;
    }

    // 解放されたが、まだ詰められていないブロックの合計
    [[nodiscard]] std::size_t DeadBytes() const noexcept
    {
        return m_used - m_liveBytes;
    }

    // ヒープの先頭から末尾（次に切り出す位置）まで
    [[nodiscard]] std::size_t UsedBytes() const noexcept
    {
        return m_used;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    [[nodiscard]] std::uint32_t LiveCount() const noexcept
    {
        return m_liveCount;
    }

    // 内部の構造が正しいかを確かめる（テスト用）
    [[nodiscard]] bool Validate() const noexcept;

private:
    struct Entry;
    struct BlockHeader;

    [[nodiscard]] Entry* EntryOf(HeapHandle handle) const noexcept;
    [[nodiscard]] BlockHeader* HeaderAt(std::size_t offset) const noexcept;

    Entry* m_entries = nullptr;
    std::uint32_t m_maxHandles = 0;
    std::uint32_t m_freeHandle = 0; // 空いているハンドルのリストの先頭
    std::uint32_t m_untouchedHandles = 0;
    std::uint32_t m_liveCount = 0;

    std::byte* m_heap = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_used = 0;      // 次に切り出す位置（ヒープの先頭からのバイト数）
    std::size_t m_liveBytes = 0;

    // デフラグの途中経過
    bool m_defragmenting = false;
    std::size_t m_scan = 0;    // 次に調べるブロック
    std::size_t m_compact = 0; // 次に生きているブロックを置く位置
};

} // namespace gmem
