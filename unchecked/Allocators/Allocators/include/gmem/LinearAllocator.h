#pragma once

#include "gmem/Alignment.h"
#include "gmem/AsanSupport.h"
#include "gmem/DebugFill.h"

#include <cstddef>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// LinearAllocator（バンプアロケータ）
//   先頭から順にメモリを切り出していくだけのアロケータ。
//   - 確保：オフセットを進めるだけ。O(1) で、本書のアロケータの中で最も速い
//   - 解放：個別の解放はできない。Reset で全部を、RewindTo でマーカー以降をまとめて解放する
//   - 断片化：起きない
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class LinearAllocator
{
public:
    // 確保の位置を表す値。GetMarker で取得し、RewindTo で巻き戻す
    using Marker = std::size_t;

    // 何も管理していない空のアロケータ。Allocate は常に nullptr を返す
    LinearAllocator() noexcept = default;

    // 任意のバッファを管理する。バッファはアロケータより長く生きること
    LinearAllocator(void* buffer, std::size_t size) noexcept;

    // アリーナの領域を管理する。OnDemand の領域なら、使った分だけコミットする
    explicit LinearAllocator(ArenaRegion& region) noexcept;

    LinearAllocator(LinearAllocator&& other) noexcept;
    LinearAllocator& operator=(LinearAllocator&& other) noexcept;
    LinearAllocator(const LinearAllocator&) = delete;
    LinearAllocator& operator=(const LinearAllocator&) = delete;

    // AddressSanitizer の毒を残したまま壊すと、そのメモリを後で使う別のコード（スタックなど）で誤検出になる
    ~LinearAllocator()
    {
        GMEM_ASAN_UNPOISON(m_begin, m_peak);
    }

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");

        // 足し算があふれないように、引き算で残りと比べる
        const std::size_t padding = AlignmentPadding(m_begin + m_offset, alignment);
        const std::size_t remaining = m_capacity - m_offset;
        if (padding > remaining || size > remaining - padding) [[unlikely]]
        {
            return nullptr;
        }

        const std::size_t newOffset = m_offset + padding + size;
        if (newOffset > m_committed) [[unlikely]]
        {
            if (!CommitUpTo(newOffset))
            {
                return nullptr;
            }
        }

        std::byte* ptr = m_begin + m_offset + padding;
        m_offset = newOffset;
        if (m_offset > m_peak)
        {
            m_peak = m_offset;
        }
        GMEM_ASAN_UNPOISON(ptr, size); // 前に巻き戻した範囲なら毒が入っているので、確保した範囲だけ抜く
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    // 個別の解放はできないので何もしない。他のアロケータのポインタを渡すとアサートに失敗する
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保したメモリではありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_offset);
    }

    // 確保したメモリをすべて解放する。コミットしたメモリはそのまま残す
    void Reset() noexcept
    {
        RewindTo(0);
    }

    [[nodiscard]] Marker GetMarker() const noexcept
    {
        return m_offset;
    }

    // marker を取得した後に確保したメモリを、まとめて解放する
    void RewindTo(Marker marker) noexcept
    {
        GMEM_ASSERT(marker <= m_offset, "マーカーが現在の位置より先にあります");
        // 詰め物の部分には前の巻き戻しの毒が残っていることがあるので、一度抜いてから埋める
        GMEM_ASAN_UNPOISON(m_begin + marker, m_offset - marker);
        DebugFill(m_begin + marker, m_offset - marker, kFreedFill);
        GMEM_ASAN_POISON(m_begin + marker, m_offset - marker); // 解放した範囲へのアクセスを検出する
        m_offset = marker;
    }

    // 領域を管理している場合、使っていない部分のコミットを解除して物理メモリを返す
    void TrimCommitted() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 使用中のバイト数（アライメントの詰め物を含む）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return m_offset;
    }

    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_capacity - m_offset;
    }

    // これまでで最も多く使ったときのバイト数。予算を決めるときの目安になる
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_peak;
    }

private:
    // [m_begin, m_begin + offset) がコミット済みになるようにする（遅い経路）
    GMEM_NOINLINE bool CommitUpTo(std::size_t offset) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_offset = 0;    // 次に切り出す位置（先頭からのバイト数）
    std::size_t m_committed = 0; // 先頭からコミット済みのバイト数
    std::size_t m_peak = 0;
    ArenaRegion* m_region = nullptr; // 領域を管理しているときだけ設定する
};

//------------------------------------------------------------------------------
// LinearScope
//   作ったときのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//   関数の中の一時的な作業領域に使う。
//------------------------------------------------------------------------------

class LinearScope
{
public:
    explicit LinearScope(LinearAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    ~LinearScope()
    {
        m_allocator.RewindTo(m_marker);
    }

    LinearScope(const LinearScope&) = delete;
    LinearScope& operator=(const LinearScope&) = delete;

private:
    LinearAllocator& m_allocator;
    LinearAllocator::Marker m_marker;
};

} // namespace gmem
