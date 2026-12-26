#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"
#include "gmem/Lock.h"
#include "gmem/SpinLock.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

namespace detail {

// スレッドに 0 〜 kMaxThreadSlots - 1 の番号（スロット）を割り当てる。
// スレッドが終わると番号は返され、後から作られたスレッドが使い回す。
// 番号が尽きていたら kNoThreadSlot を返す
inline constexpr std::uint32_t kMaxThreadSlots = 64;
inline constexpr std::uint32_t kNoThreadSlot = 0xFFFF'FFFF;
[[nodiscard]] std::uint32_t ThisThreadSlot() noexcept;

} // namespace detail

//------------------------------------------------------------------------------
// ThreadCachedPool
//   スレッドごとの手元の在庫（キャッシュ）を持つ、固定長のプール。
//   - 確保：手元の在庫から取り出す。在庫がなければ、共有の倉庫からまとめて kBatchSize 個を取ってくる
//   - 解放：手元の在庫に戻す。在庫があふれたら、共有の倉庫にまとめて kBatchSize 個を返す
//   ほとんどの確保と解放は手元だけで終わり、ロックもアトミック操作も使わない。
//   別のスレッドが確保したブロックも、解放したスレッドの在庫に入る（ブロックはどれも同じ大きさなので区別しない）。
//------------------------------------------------------------------------------

class ThreadCachedPool
{
public:
    static constexpr std::uint32_t kCacheCapacity = 64; // 手元の在庫の最大数
    static constexpr std::uint32_t kBatchSize = 32;     // 倉庫とまとめてやりとりする数

    // blockCount 個のブロックに必要な倉庫の管理領域の大きさ
    [[nodiscard]] static constexpr std::size_t MetadataSize(std::size_t blockCount) noexcept
    {
        return blockCount * sizeof(void*);
    }

    ThreadCachedPool(void* buffer, std::size_t bufferSize, std::size_t blockSize, std::size_t blockAlignment,
                     void* metadata, std::size_t metadataSize) noexcept;

    ThreadCachedPool(const ThreadCachedPool&) = delete;
    ThreadCachedPool& operator=(const ThreadCachedPool&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    [[nodiscard]] void* AllocateBlock() noexcept
    {
        const std::uint32_t slot = detail::ThisThreadSlot();
        if (slot == detail::kNoThreadSlot) [[unlikely]]
        {
            return AllocateFromDepot(); // スロットが尽きたスレッドは、毎回倉庫を使う
        }
        Cache& cache = m_caches[slot].value;
        if (cache.count == 0 && !Refill(cache)) [[unlikely]]
        {
            return nullptr;
        }
        void* block = cache.blocks[--cache.count];
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(Owns(ptr), "このプールのブロックではありません");
        DebugFill(ptr, m_blockSize, kFreedFill);

        const std::uint32_t slot = detail::ThisThreadSlot();
        if (slot == detail::kNoThreadSlot) [[unlikely]]
        {
            ReturnToDepot(&ptr, 1);
            return;
        }
        Cache& cache = m_caches[slot].value;
        if (cache.count == kCacheCapacity) [[unlikely]]
        {
            Flush(cache, kBatchSize); // 在庫があふれたら、半分を倉庫に返す
        }
        cache.blocks[cache.count++] = ptr;
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_blockCount * m_blockSize);
    }

    // 呼んだスレッドの在庫を、すべて倉庫に返す（スレッドが終わる前などに呼ぶ）
    void FlushThisThread() noexcept;

    // すべてのスレッドの在庫を倉庫に返す。どのスレッドもこのプールを使っていないときに呼ぶこと
    void FlushAllUnsafe() noexcept;

    // 倉庫にある空きブロックの数と、まだ一度も使っていないブロックの数の合計（在庫は含まない）
    [[nodiscard]] std::size_t DepotFreeCount() const noexcept;

    [[nodiscard]] std::size_t BlockCount() const noexcept
    {
        return m_blockCount;
    }

private:
    struct Cache
    {
        std::uint32_t count = 0;
        void* blocks[kCacheCapacity];
    };

    GMEM_NOINLINE bool Refill(Cache& cache) noexcept;
    GMEM_NOINLINE void Flush(Cache& cache, std::uint32_t count) noexcept;
    [[nodiscard]] void* AllocateFromDepot() noexcept;
    void ReturnToDepot(void* const* blocks, std::uint32_t count) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    std::size_t m_blockCount = 0;

    // 共有の倉庫：解放されたブロックのポインタを積んだスタックと、未使用のブロックの切り出し位置。
    // まとめて出し入れするので、ロックを取る回数は kBatchSize 回の確保・解放に1回程度
    alignas(kCacheLineSize) SrwLock m_depotLock;
    void** m_depot = nullptr;
    std::size_t m_depotCount = 0;
    std::size_t m_untouched = 0;

    // スレッドごとの在庫。スレッドどうしのフォールスシェアリングを防ぐため、キャッシュラインに分けて置く
    std::array<CacheAligned<Cache>, detail::kMaxThreadSlots> m_caches{};
};

} // namespace gmem
