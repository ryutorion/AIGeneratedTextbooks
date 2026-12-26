#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <new>

namespace gmem {

class ArenaRegion;

// ダブルエンドスタックのどちらの端か
enum class StackEnd : std::uint8_t
{
    Lower, // 先頭（低いアドレス）から上へ伸びるスタック
    Upper, // 末尾（高いアドレス）から下へ伸びるスタック
};

//------------------------------------------------------------------------------
// DoubleEndedStackAllocator
//   1つのメモリの両端から、2つのスタックを向かい合わせに伸ばすアロケータ。
//   それぞれのスタックは、第8章のスタックアロケータと同じく LIFO の順番で解放できる。
//   2つのスタックがぶつかるまで、空き領域をどちらにでも使える。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class DoubleEndedStackAllocator
{
    struct Footer;

public:
    struct Marker
    {
        std::size_t offset;
        const Footer* top;
    };

    // 片方の端だけを、普通のアロケータ（Allocator concept）として見せるクラス
    class View;

    static constexpr std::size_t kFooterSize = 3 * sizeof(void*);

    DoubleEndedStackAllocator() noexcept = default;
    DoubleEndedStackAllocator(void* buffer, std::size_t size) noexcept;

    // 上のスタックは末尾から使うので、先頭から順にコミットする OnDemand の領域は使えない。
    // Upfront の領域（全体がコミット済み）を渡すこと。
    explicit DoubleEndedStackAllocator(ArenaRegion& region) noexcept;

    // ムーブすると、ムーブ元から作った View は使えなくなる
    DoubleEndedStackAllocator(DoubleEndedStackAllocator&& other) noexcept;
    DoubleEndedStackAllocator& operator=(DoubleEndedStackAllocator&& other) noexcept;
    DoubleEndedStackAllocator(const DoubleEndedStackAllocator&) = delete;
    DoubleEndedStackAllocator& operator=(const DoubleEndedStackAllocator&) = delete;

    [[nodiscard]] void* Allocate(StackEnd end, std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        return end == StackEnd::Lower ? AllocateLower(size, alignment) : AllocateUpper(size, alignment);
    }

    // end のスタックで最後に確保したブロックを解放する。それ以外はアサートに失敗し、何もしない
    void Deallocate(StackEnd end, void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return Owns(StackEnd::Lower, ptr) || Owns(StackEnd::Upper, ptr);
    }

    // ptr が end のスタックの使用中の範囲にあれば true
    [[nodiscard]] bool Owns(StackEnd end, const void* ptr) const noexcept
    {
        return end == StackEnd::Lower ? IsInRange(ptr, m_begin, m_lower)
                                      : IsInRange(ptr, m_begin + m_upper, m_capacity - m_upper);
    }

    [[nodiscard]] Marker GetMarker(StackEnd end) const noexcept
    {
        return end == StackEnd::Lower ? Marker{m_lower, m_lowerTop} : Marker{m_upper, m_upperTop};
    }

    void RewindTo(StackEnd end, const Marker& marker) noexcept;

    // 片方のスタックだけを空にする
    void Reset(StackEnd end) noexcept
    {
        RewindTo(end, end == StackEnd::Lower ? Marker{0, nullptr} : Marker{m_capacity, nullptr});
    }

    // 両方のスタックを空にする
    void ResetAll() noexcept
    {
        Reset(StackEnd::Lower);
        Reset(StackEnd::Upper);
    }

    [[nodiscard]] View GetView(StackEnd end) noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // end のスタックの使用中のバイト数（フッタと詰め物を含む）
    [[nodiscard]] std::size_t Used(StackEnd end) const noexcept
    {
        return end == StackEnd::Lower ? m_lower : m_capacity - m_upper;
    }

    // 2つのスタックの間の空き
    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_upper - m_lower;
    }

    // 2つのスタックの使用量の合計の、これまでの最大値
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_peak;
    }

private:
    // ブロックのそばに置く管理情報（第8章のフッタと同じ）
    struct Footer
    {
        std::size_t before;     // このブロックを確保する前の位置
        const Footer* previous; // 同じスタックの1つ前のブロックのフッタ
        void* block;            // このブロックの先頭
    };
    static_assert(sizeof(Footer) == kFooterSize);

    // [offset, limit) の中で、offset から上へ size バイトを切り出す。成功するとブロックの位置を返し、offset を進める
    [[nodiscard]] bool BumpUp(std::size_t& offset, std::size_t size, std::size_t alignment, std::size_t limit,
                              std::size_t& blockOffset) const noexcept
    {
        const std::size_t padding = AlignmentPadding(m_begin + offset, alignment);
        const std::size_t remaining = limit - offset;
        if (padding > remaining || size > remaining - padding)
        {
            return false;
        }
        blockOffset = offset + padding;
        offset = blockOffset + size;
        return true;
    }

    // [limit, offset) の中で、offset から下へ size バイトを切り出す。成功するとブロックの位置を返し、offset を下げる
    [[nodiscard]] bool BumpDown(std::size_t& offset, std::size_t size, std::size_t alignment, std::size_t limit,
                                std::size_t& blockOffset) const noexcept
    {
        const std::size_t remaining = offset - limit;
        if (size > remaining)
        {
            return false;
        }
        const std::size_t candidate = offset - size;
        // 下へ伸ばすときは、アドレスをアライメントの倍数に「切り下げる」
        const std::size_t padding = ToAddress(m_begin + candidate) & (alignment - 1);
        if (padding > candidate - limit)
        {
            return false;
        }
        blockOffset = candidate - padding;
        offset = blockOffset;
        return true;
    }

    void* AllocateLower(std::size_t size, std::size_t alignment) noexcept
    {
        std::size_t offset = m_lower;
        std::size_t blockOffset = 0;
        std::size_t footerOffset = 0;
        // ブロックの後ろにフッタを置く。どちらかが入らなければ、何も変えずに失敗する
        if (!BumpUp(offset, size, alignment, m_upper, blockOffset) ||
            !BumpUp(offset, sizeof(Footer), alignof(Footer), m_upper, footerOffset)) [[unlikely]]
        {
            return nullptr;
        }

        void* block = m_begin + blockOffset;
        m_lowerTop = ::new (m_begin + footerOffset) Footer{m_lower, m_lowerTop, block};
        m_lower = offset;
        UpdatePeak();
        DebugFill(block, size, kAllocatedFill);
        return block;
    }

    void* AllocateUpper(std::size_t size, std::size_t alignment) noexcept
    {
        std::size_t offset = m_upper;
        std::size_t blockOffset = 0;
        std::size_t footerOffset = 0;
        // 下へ伸びるので、ブロックの下（低いアドレス側）にフッタを置く
        if (!BumpDown(offset, size, alignment, m_lower, blockOffset) ||
            !BumpDown(offset, sizeof(Footer), alignof(Footer), m_lower, footerOffset)) [[unlikely]]
        {
            return nullptr;
        }

        void* block = m_begin + blockOffset;
        m_upperTop = ::new (m_begin + footerOffset) Footer{m_upper, m_upperTop, block};
        m_upper = offset;
        UpdatePeak();
        DebugFill(block, size, kAllocatedFill);
        return block;
    }

    void UpdatePeak() noexcept
    {
        const std::size_t used = m_lower + (m_capacity - m_upper);
        if (used > m_peak)
        {
            m_peak = used;
        }
    }

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_lower = 0; // 下のスタックの終わり（先頭からのバイト数）
    std::size_t m_upper = 0; // 上のスタックの始まり（先頭からのバイト数）
    std::size_t m_peak = 0;
    const Footer* m_lowerTop = nullptr;
    const Footer* m_upperTop = nullptr;
};

//------------------------------------------------------------------------------
// DoubleEndedStackAllocator::View
//   片方の端を Allocator concept に合わせて見せる。AllocatorAdapter に渡せば IAllocator にもなる。
//------------------------------------------------------------------------------

class DoubleEndedStackAllocator::View
{
public:
    View(DoubleEndedStackAllocator& allocator, StackEnd end) noexcept : m_allocator(&allocator), m_end(end) {}

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_allocator->Allocate(m_end, size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        m_allocator->Deallocate(m_end, ptr);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_allocator->Owns(m_end, ptr);
    }

    void Reset() noexcept
    {
        m_allocator->Reset(m_end);
    }

    [[nodiscard]] StackEnd End() const noexcept
    {
        return m_end;
    }

private:
    DoubleEndedStackAllocator* m_allocator;
    StackEnd m_end;
};

inline DoubleEndedStackAllocator::View DoubleEndedStackAllocator::GetView(StackEnd end) noexcept
{
    return View(*this, end);
}

//------------------------------------------------------------------------------
// DoubleEndedStackScope
//   片方のスタックのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//------------------------------------------------------------------------------

class DoubleEndedStackScope
{
public:
    DoubleEndedStackScope(DoubleEndedStackAllocator& allocator, StackEnd end) noexcept
        : m_allocator(allocator), m_end(end), m_marker(allocator.GetMarker(end))
    {
    }

    ~DoubleEndedStackScope()
    {
        m_allocator.RewindTo(m_end, m_marker);
    }

    DoubleEndedStackScope(const DoubleEndedStackScope&) = delete;
    DoubleEndedStackScope& operator=(const DoubleEndedStackScope&) = delete;

private:
    DoubleEndedStackAllocator& m_allocator;
    StackEnd m_end;
    DoubleEndedStackAllocator::Marker m_marker;
};

} // namespace gmem
