#pragma once

#include "gmem/LinearAllocator.h"

#include <cstddef>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// StackAllocator
//   リニアアロケータに「確保と逆の順番（LIFO）なら個別に解放できる」機能を足したもの。
//   - 確保：リニアアロケータで確保し、ブロックの後ろに小さなフッタを置く
//   - 解放：一番上（最後に確保した）ブロックだけを解放できる。それ以外はアサートに失敗する
//   - マーカーとスコープで、まとめて巻き戻すこともできる
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class StackAllocator
{
    struct Footer;

public:
    // 確保の位置を表す値。GetMarker で取得し、RewindTo で巻き戻す
    struct Marker
    {
        LinearAllocator::Marker linear;
        const Footer* top;
    };

    // 1回の確保ごとに使う管理情報の大きさ（アライメントの詰め物を除く）
    static constexpr std::size_t kFooterSize = 3 * sizeof(void*);

    StackAllocator() noexcept = default;
    StackAllocator(void* buffer, std::size_t size) noexcept : m_linear(buffer, size) {}
    explicit StackAllocator(ArenaRegion& region) noexcept : m_linear(region) {}

    StackAllocator(StackAllocator&& other) noexcept;
    StackAllocator& operator=(StackAllocator&& other) noexcept;
    StackAllocator(const StackAllocator&) = delete;
    StackAllocator& operator=(const StackAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        const LinearAllocator::Marker before = m_linear.GetMarker();

        void* block = m_linear.Allocate(size, alignment);
        if (block == nullptr) [[unlikely]]
        {
            return nullptr;
        }

        // ブロックの直後にフッタを置く。フッタが入らなければ、ブロックの確保も取り消す
        void* footerMemory = m_linear.Allocate(sizeof(Footer), alignof(Footer));
        if (footerMemory == nullptr) [[unlikely]]
        {
            m_linear.RewindTo(before);
            return nullptr;
        }

        m_top = ::new (footerMemory) Footer{before, m_top, block};
        return block;
    }

    // 最後に確保したブロックを解放する。それ以外のブロックを渡すとアサートに失敗し、何もしない
    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        if (m_top == nullptr || m_top->block != ptr) [[unlikely]]
        {
            GMEM_ASSERT(false, "StackAllocator は確保と逆の順番（LIFO）でしか解放できません");
            return;
        }

        // RewindTo でフッタも解放される（Debug では埋め尽くされる）ので、先に読み出しておく
        const Footer top = *m_top;
        m_linear.RewindTo(top.before);
        m_top = top.previous;
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_linear.Owns(ptr);
    }

    void Reset() noexcept
    {
        m_linear.Reset();
        m_top = nullptr;
    }

    [[nodiscard]] Marker GetMarker() const noexcept
    {
        return {m_linear.GetMarker(), m_top};
    }

    // marker を取得した後に確保したブロックを、まとめて解放する
    void RewindTo(const Marker& marker) noexcept
    {
        m_linear.RewindTo(marker.linear);
        m_top = marker.top;
    }

    void TrimCommitted() noexcept
    {
        m_linear.TrimCommitted();
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_linear.Capacity();
    }

    // 使用中のバイト数（フッタとアライメントの詰め物を含む）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return m_linear.Used();
    }

    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_linear.Remaining();
    }

    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_linear.PeakUsed();
    }

    // 一番上のブロック（次に解放できるブロック）。空なら nullptr
    [[nodiscard]] void* Top() const noexcept
    {
        return m_top != nullptr ? m_top->block : nullptr;
    }

private:
    // ブロックの直後に置く管理情報。一番上のフッタから、前のフッタへとたどれる
    struct Footer
    {
        LinearAllocator::Marker before; // このブロックを確保する前の位置
        const Footer* previous;         // 1つ下のブロックのフッタ
        void* block;                    // このブロックの先頭（LIFO の確認に使う）
    };
    static_assert(sizeof(Footer) == kFooterSize);

    LinearAllocator m_linear;
    const Footer* m_top = nullptr; // 一番上のブロックのフッタ
};

//------------------------------------------------------------------------------
// StackScope
//   作ったときのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//------------------------------------------------------------------------------

class StackScope
{
public:
    explicit StackScope(StackAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    ~StackScope()
    {
        m_allocator.RewindTo(m_marker);
    }

    StackScope(const StackScope&) = delete;
    StackScope& operator=(const StackScope&) = delete;

private:
    StackAllocator& m_allocator;
    StackAllocator::Marker m_marker;
};

} // namespace gmem
