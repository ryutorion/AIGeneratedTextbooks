#pragma once

#include "gmem/Allocator.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <source_location>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// DebugAllocator<A>
//   どんなアロケータにも、デバッグ用の機能を足すラッパ。
//   - ガードバイト：ブロックの前後に決まった値（0xFD）を置き、解放のときに壊れていないか確かめる
//   - 確保した場所の記録：std::source_location で、どのファイルの何行目で確保したかを覚える
//   - リークの検出：生きているブロックをリストにつなぎ、残っているものを報告する
//   - 二重解放の検出：解放したブロックのヘッダに印を付ける
//   管理情報はブロックの前のヘッダに置くので、追加のメモリの確保は一切しない。スレッドセーフではない。
//
//   [Header][前のガード 16][利用者のメモリ ...][後ろのガード 16]
//                          ↑返すポインタ
//------------------------------------------------------------------------------

// 生きているブロックの情報（リークの報告に使う）
struct DebugAllocationInfo
{
    const void* ptr;
    std::size_t size;
    std::uint64_t id; // 何番目の確保か（1 から）
    std::source_location location;
};

template <Allocator A>
class DebugAllocator
{
public:
    static constexpr std::size_t kGuardSize = 16;
    static constexpr std::byte kGuardFill{0xFD}; // MSVC のデバッグ版 CRT と同じ「立ち入り禁止」の値

    template <class... Args>
    explicit DebugAllocator(Args&&... args) : m_allocator(std::forward<Args>(args)...)
    {
    }

    DebugAllocator(const DebugAllocator&) = delete;
    DebugAllocator& operator=(const DebugAllocator&) = delete;

    // location は既定の引数で、呼び出した場所が自動的に入る
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment,
                                 std::source_location location = std::source_location::current()) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        const std::size_t align = alignment > alignof(Header) ? alignment : alignof(Header);
        // 利用者のメモリの前に、ヘッダと前のガードが入る余白をとる（利用者のメモリのアライメントを保つ）
        const std::size_t prefix = AlignUp(sizeof(Header) + kGuardSize, align);
        if (size > SIZE_MAX - prefix - kGuardSize)
        {
            return nullptr;
        }
        auto* base = static_cast<std::byte*>(m_allocator.Allocate(prefix + size + kGuardSize, align));
        if (base == nullptr)
        {
            return nullptr;
        }

        std::byte* user = base + prefix;
        Header* header = HeaderOf(user);
        ::new (header) Header{kLiveMagic, size, prefix, ++m_nextId, location, nullptr, m_live};
        if (m_live != nullptr)
        {
            m_live->prev = header;
        }
        m_live = header;
        ++m_liveCount;

        std::memset(user - kGuardSize, static_cast<int>(kGuardFill), kGuardSize);
        std::memset(user + size, static_cast<int>(kGuardFill), kGuardSize);
        std::memset(user, static_cast<int>(kAllocatedFill), size); // 埋め尽くしは常に行う
        return user;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        auto* user = static_cast<std::byte*>(ptr);
        Header* header = HeaderOf(user);
        if (header->magic != kLiveMagic)
        {
            // 二重解放か、このアロケータのものではないポインタ。何もしない
            ++m_errorCount;
            GMEM_ASSERT(false, header->magic == kFreedMagic ? "二重解放です" : "このアロケータが確保したメモリではありません");
            return;
        }
        if (!CheckGuards(*header))
        {
            ++m_errorCount;
            std::fprintf(stderr, "ガードバイトが壊れています：%s(%u) で確保した %zu バイトのブロック（%llu 番目の確保）\n",
                         header->location.file_name(), static_cast<unsigned>(header->location.line()), header->size,
                         static_cast<unsigned long long>(header->id));
            GMEM_ASSERT(false, "ブロックの範囲の外に書き込まれています（バッファオーバーラン）");
        }

        // 生きているブロックのリストから外す
        if (header->prev != nullptr)
        {
            header->prev->next = header->next;
        }
        else
        {
            m_live = header->next;
        }
        if (header->next != nullptr)
        {
            header->next->prev = header->prev;
        }
        --m_liveCount;

        header->magic = kFreedMagic;
        std::memset(user, static_cast<int>(kFreedFill), header->size);
        m_allocator.Deallocate(user - header->prefix);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        return m_allocator.Owns(ptr);
    }

    // 生きているブロックの数
    [[nodiscard]] std::size_t LiveCount() const noexcept
    {
        return m_liveCount;
    }

    // これまでに検出した誤り（二重解放、ガードバイトの破壊）の数
    [[nodiscard]] std::size_t ErrorCount() const noexcept
    {
        return m_errorCount;
    }

    // 生きているすべてのブロックについて function(info) を呼ぶ（新しい順）
    template <class Function>
    void ForEachLive(Function&& function) const
    {
        for (const Header* header = m_live; header != nullptr; header = header->next)
        {
            function(DebugAllocationInfo{UserOf(header), header->size, header->id, header->location});
        }
    }

    // 生きているすべてのブロックのガードバイトを確かめ、壊れているものの数を返す
    [[nodiscard]] std::size_t CheckAllGuards() const noexcept
    {
        std::size_t corrupted = 0;
        for (const Header* header = m_live; header != nullptr; header = header->next)
        {
            corrupted += CheckGuards(*header) ? 0 : 1;
        }
        return corrupted;
    }

    // 生きているブロック（リーク）を、確保した場所とともに out に書き出す。リークの数を返す
    std::size_t ReportLeaks(std::FILE* out) const
    {
        ForEachLive([out](const DebugAllocationInfo& info) {
            std::fprintf(out, "%s(%u): リーク：%zu バイト（%llu 番目の確保）\n", info.location.file_name(),
                         static_cast<unsigned>(info.location.line()), info.size,
                         static_cast<unsigned long long>(info.id));
        });
        return m_liveCount;
    }

    [[nodiscard]] A& Inner() noexcept
    {
        return m_allocator;
    }

private:
    static constexpr std::uint32_t kLiveMagic = 0xA11C'A7ED;
    static constexpr std::uint32_t kFreedMagic = 0xF4EE'D0FF;

    struct Header
    {
        std::uint32_t magic;
        std::size_t size;
        std::size_t prefix; // ブロックの先頭から利用者のメモリまでのバイト数
        std::uint64_t id;
        std::source_location location;
        Header* prev;
        Header* next;
    };

    static Header* HeaderOf(std::byte* user) noexcept
    {
        return std::launder(reinterpret_cast<Header*>(user - kGuardSize - sizeof(Header)));
    }

    static const std::byte* UserOf(const Header* header) noexcept
    {
        return reinterpret_cast<const std::byte*>(header) + sizeof(Header) + kGuardSize;
    }

    static bool CheckGuards(const Header& header) noexcept
    {
        const std::byte* user = UserOf(&header);
        for (std::size_t i = 0; i < kGuardSize; ++i)
        {
            if (user[-1 - static_cast<std::ptrdiff_t>(i)] != kGuardFill || user[header.size + i] != kGuardFill)
            {
                return false;
            }
        }
        return true;
    }

    A m_allocator;
    Header* m_live = nullptr;
    std::size_t m_liveCount = 0;
    std::size_t m_errorCount = 0;
    std::uint64_t m_nextId = 0;
};

//------------------------------------------------------------------------------
// MaybeDebugAllocator<A>
//   GMEM_ENABLE_DEBUG_ALLOCATOR が有効なら DebugAllocator<A>、無効なら A そのもの。
//   無効な構成では、ラッパの層そのものが消えるので、コストはまったくかからない。
//   どちらも同じ引数で構築でき、Allocate / Deallocate の呼び出し方も同じ。
//------------------------------------------------------------------------------

template <Allocator A>
using MaybeDebugAllocator = std::conditional_t<GMEM_ENABLE_DEBUG_ALLOCATOR, DebugAllocator<A>, A>;

} // namespace gmem
