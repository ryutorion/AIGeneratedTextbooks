#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"
#include "gmem/TlsfAllocator.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// SizeClassAllocator（スラブアロケータ）
//   小さな確保を、決まった大きさ（サイズクラス）に切り上げ、クラスごとのプールで扱うアロケータ。
//   - 小さな確保（kMaxSmallSize 以下）：64KB のページ（スラブ）を同じ大きさのブロックに分けて使う
//   - 大きな確保：別の領域の TLSF に任せる
//   スラブの先頭にヘッダを置き、ブロックのアドレスを 64KB に切り下げるだけでヘッダが分かる。
//   そのため、ブロックごとのヘッダは要らない。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class SizeClassAllocator
{
public:
    static constexpr std::size_t kSlabSize = 64 * 1024;   // スラブ（ページ）の大きさ。アドレスもこの倍数にそろえる
    static constexpr std::size_t kMaxSmallSize = 2048;    // これより大きい確保は TLSF に任せる
    static constexpr std::size_t kMaxSmallAlignment = 64; // これより大きいアライメントも TLSF に任せる
    static constexpr std::size_t kClassCount = 24;

    // クラスごとのブロックの大きさ。小さいほど細かく、大きいほど粗く刻む（無駄は最大で 2〜3 割）
    static constexpr std::array<std::uint32_t, kClassCount> kClassSizes = {
        16,   32,   48,   64,   80,   96,   112,  128,  // 16 刻み
        160,  192,  224,  256,                          // 32 刻み
        320,  384,  448,  512,                          // 64 刻み
        640,  768,  896,  1024,                         // 128 刻み
        1280, 1536, 1792, 2048,                         // 256 刻み
    };

    // size バイトを入れられる最小のクラスの番号。size は 1 以上 kMaxSmallSize 以下
    [[nodiscard]] static constexpr std::uint32_t ClassIndexFor(std::size_t size) noexcept
    {
        return kSizeToClass[(size + 15) / 16];
    }

    SizeClassAllocator() noexcept = default;

    // smallRegion からスラブを切り出し（OnDemand でもよい）、大きな確保は largeRegion（Upfront）の TLSF で扱う
    SizeClassAllocator(ArenaRegion& smallRegion, ArenaRegion& largeRegion) noexcept;

    SizeClassAllocator(const SizeClassAllocator&) = delete;
    SizeClassAllocator& operator=(const SizeClassAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept;

    // size バイトを（16 バイト以下のアライメントで）確保したときに、実際に使えるバイト数。
    // 小さな確保はクラスの大きさに切り上げられるので、その分も使える（第24章の allocate_at_least で使う）
    [[nodiscard]] std::size_t UsableSize(std::size_t size) const noexcept
    {
        if (size == 0 || size > kMaxSmallSize)
        {
            return size;
        }
        return kClassSizes[ClassIndexFor(size)];
    }

    // クラスごとの使用状況
    struct ClassStats
    {
        std::uint32_t blockSize = 0;
        std::size_t usedBlocks = 0;
        std::size_t slabs = 0; // このクラスが使っているスラブの数
    };
    [[nodiscard]] ClassStats GetClassStats(std::uint32_t classIndex) const noexcept;

    // これまでに切り出したスラブの数と、空いて再利用を待っているスラブの数
    [[nodiscard]] std::size_t SlabCount() const noexcept
    {
        return m_slabCount;
    }

    [[nodiscard]] std::size_t FreeSlabCount() const noexcept
    {
        return m_freeSlabCount;
    }

    [[nodiscard]] TlsfAllocator& LargeAllocator() noexcept
    {
        return m_large;
    }

private:
    struct Slab;

    // 大きさ（16 バイト単位）からクラスの番号を引く表（コンパイル時に作る）
    static constexpr std::array<std::uint8_t, kMaxSmallSize / 16 + 1> kSizeToClass = [] {
        std::array<std::uint8_t, kMaxSmallSize / 16 + 1> table{};
        std::uint8_t classIndex = 0;
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            while (kClassSizes[classIndex] < i * 16)
            {
                ++classIndex;
            }
            table[i] = classIndex;
        }
        return table;
    }();

    [[nodiscard]] void* AllocateSmall(std::uint32_t classIndex) noexcept;
    [[nodiscard]] Slab* AcquireSlab(std::uint32_t classIndex) noexcept;
    void ReleaseSlab(Slab* slab) noexcept;
    void LinkPartial(Slab* slab) noexcept;
    void UnlinkPartial(Slab* slab) noexcept;
    [[nodiscard]] Slab* SlabOf(const void* ptr) const noexcept;

    ArenaRegion* m_smallRegion = nullptr;
    std::byte* m_slabBegin = nullptr;  // 最初のスラブ（64KB 境界）
    std::byte* m_slabEnd = nullptr;    // 切り出せる範囲の終わり
    std::byte* m_slabNext = nullptr;   // まだ一度も使っていないスラブの先頭
    Slab* m_freeSlabs = nullptr;       // 空になって返されたスラブのリスト
    std::size_t m_slabCount = 0;
    std::size_t m_freeSlabCount = 0;
    std::array<Slab*, kClassCount> m_partial{}; // クラスごとの「空きブロックのあるスラブ」のリスト
    std::array<std::size_t, kClassCount> m_usedBlocks{};
    std::array<std::size_t, kClassCount> m_classSlabs{};
    TlsfAllocator m_large;
};

} // namespace gmem
