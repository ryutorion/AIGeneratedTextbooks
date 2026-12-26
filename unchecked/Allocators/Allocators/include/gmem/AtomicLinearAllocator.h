#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// AtomicLinearAllocator
//   複数のスレッドから同時に確保できるリニアアロケータ。ロックを使わず、fetch_add 1回で確保する。
//   - 確保：オフセットを fetch_add で進めるだけ。どのスレッドも待たされない（wait-free）
//   - 解放：個別の解放はできない。Reset で全部を解放する
//   - Reset は、どのスレッドも確保していないとき（フレームの区切りなど）に1つのスレッドから呼ぶ
//------------------------------------------------------------------------------

class AtomicLinearAllocator
{
public:
    // 確保の単位。大きさをこの倍数に切り上げると、オフセットが常にこの倍数になる
    static constexpr std::size_t kGranularity = kDefaultAlignment;

    AtomicLinearAllocator() noexcept = default;
    AtomicLinearAllocator(void* buffer, std::size_t size) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit AtomicLinearAllocator(ArenaRegion& region) noexcept;

    AtomicLinearAllocator(const AtomicLinearAllocator&) = delete;
    AtomicLinearAllocator& operator=(const AtomicLinearAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        if (size > m_capacity)
        {
            return nullptr;
        }

        // オフセットは常に 16 の倍数なので、16 以下のアライメントは何もしなくてもそろう。
        // それより大きいアライメントは、余分に確保した範囲の中でそろえる（最大で alignment - 16 バイトの無駄）
        const std::size_t extra = alignment > kGranularity ? alignment - kGranularity : 0;
        const std::size_t reserve = AlignUp(size, kGranularity) + extra;

        // fetch_add は必ず成功する。他のスレッドと同時に呼んでも、それぞれ違う範囲が返る
        const std::size_t offset = m_offset.fetch_add(reserve, std::memory_order_relaxed);
        if (offset > m_capacity || reserve > m_capacity - offset) [[unlikely]]
        {
            return nullptr; // 容量を超えた。オフセットは進んだままだが、以後の確保もすべて失敗するだけ
        }

        std::byte* ptr = AlignUp(m_begin + offset, alignment);
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    // 個別の解放はできないので何もしない
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保したメモリではありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, Used());
    }

    // すべてを解放する。他のスレッドが確保していないときに呼ぶこと
    void Reset() noexcept;

    // 使用中のバイト数（容量を超えて失敗した分は含まない）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return std::min(m_offset.load(std::memory_order_relaxed), m_capacity);
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // これまでの Reset の直前の使用量の最大値
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return std::max(m_peak, Used());
    }

    //--------------------------------------------------------------------------
    // UserScope：このアロケータを使っている間、利用者の数を数える RAII クラス。
    // ジョブの始めに作り、終わりに壊す。利用者がいるのに Reset するとアサートに失敗する
    //--------------------------------------------------------------------------
    class UserScope
    {
    public:
        explicit UserScope(AtomicLinearAllocator& allocator) noexcept : m_allocator(allocator)
        {
            m_allocator.m_activeUsers.fetch_add(1, std::memory_order_acquire);
        }

        ~UserScope()
        {
            m_allocator.m_activeUsers.fetch_sub(1, std::memory_order_release);
        }

        UserScope(const UserScope&) = delete;
        UserScope& operator=(const UserScope&) = delete;

    private:
        AtomicLinearAllocator& m_allocator;
    };

    //--------------------------------------------------------------------------
    // LocalBuffer：1つのスレッドだけが使う、チャンク単位の切り出し口。
    //   親のアロケータから chunkSize バイトのチャンクを fetch_add 1回で受け取り、その中では
    //   アトミック操作なしでリニアアロケータと同じように切り出す。
    //   アトミック操作の回数がチャンクごとに1回になるので、多数のスレッドでも競合しにくい。
    //   チャンクの使い残しは無駄になる。親を Reset する前に、LocalBuffer を壊すか Reset すること
    //--------------------------------------------------------------------------
    class LocalBuffer
    {
    public:
        explicit LocalBuffer(AtomicLinearAllocator& parent, std::size_t chunkSize = 64 * 1024) noexcept
            : m_parent(&parent), m_chunkSize(chunkSize)
        {
        }

        [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
        {
            std::byte* ptr = AlignUp(m_cursor, alignment);
            if (m_cursor == nullptr || ptr > m_end || size > static_cast<std::size_t>(m_end - ptr)) [[unlikely]]
            {
                return Refill(size, alignment);
            }
            m_cursor = ptr + size;
            return ptr;
        }

        void Deallocate(void*) noexcept {}

        // 手元のチャンクを捨てる（親の Reset の前に呼ぶ）
        void Reset() noexcept
        {
            m_cursor = nullptr;
            m_end = nullptr;
        }

    private:
        GMEM_NOINLINE void* Refill(std::size_t size, std::size_t alignment) noexcept
        {
            // 大きな確保は、チャンクを経由せずに親から直接受け取る
            if (size + alignment > m_chunkSize / 4)
            {
                return m_parent->Allocate(size, alignment);
            }
            auto* chunk = static_cast<std::byte*>(m_parent->Allocate(m_chunkSize, kGranularity));
            if (chunk == nullptr)
            {
                return nullptr;
            }
            m_cursor = chunk;
            m_end = chunk + m_chunkSize;
            return Allocate(size, alignment);
        }

        AtomicLinearAllocator* m_parent;
        std::size_t m_chunkSize;
        std::byte* m_cursor = nullptr;
        std::byte* m_end = nullptr;
    };

private:
    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_peak = 0;
    // 確保のたびに全スレッドが書き込む変数なので、他のメンバと別のキャッシュラインに置く
    alignas(kCacheLineSize) std::atomic<std::size_t> m_offset{0};
    alignas(kCacheLineSize) std::atomic<std::uint32_t> m_activeUsers{0};
};

} // namespace gmem
