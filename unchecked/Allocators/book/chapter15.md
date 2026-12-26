# 第15章 サイズクラス（スラブ）アロケータ

[← 前章：バディアロケータ](chapter14.md) ｜ [目次へ戻る](README.md) ｜ [次章：再配置可能ヒープとデフラグメンテーション →](chapter16.md)

[第11章](chapter11.md)のプールアロケータは、確保も解放も約 3ns と非常に速く、断片化もしませんでした。弱点は、1つのプールが1つの大きさしか扱えないことでした。

では、**大きさごとにプールを用意**すればどうでしょうか。16 バイト用、32 バイト用、48 バイト用、……と用意しておき、要求の大きさに応じて使うプールを選びます。要求は、いちばん近いプールの大きさに切り上げます。これが**サイズクラスアロケータ**です。各プールの大きさを**サイズクラス**と呼びます。

この考え方は、Solaris のカーネルで生まれた**スラブアロケータ**（Jeff Bonwick、1994 年）に始まり、現代の高速な汎用アロケータ（jemalloc、tcmalloc、mimalloc など）のほぼすべてが、小さな確保にこの方式を使っています。本章では、小さな確保をサイズクラスで、大きな確保を[第13章](chapter13.md)の TLSF で扱う、2段構えのアロケータを作ります。

## 15.1 原理：複数のプールを束ねて小オブジェクトを高速化

ゲームの確保の大半は小さなものです。[第6章](chapter06.md)のトレースでも、確保の 60% は 64 バイト以下、90% は 512 バイト以下でした。小さな確保に特化した仕組みを作れば、全体が大きく速くなります。

```mermaid
flowchart LR
    Request["Allocate(size)"] --> Check{"size ≤ 2048 ?"}
    Check -->|はい| Class["サイズクラスを選ぶ<br/>（表を引くだけ）"]
    Class --> Slab["そのクラスのスラブから<br/>ブロックを取り出す（O(1)）"]
    Check -->|いいえ| Tlsf["TLSF で確保"]
```

小さな確保は、次の手順で処理します。

1. 大きさからサイズクラスを求める（表を1回引くだけ）
2. そのクラスの「空きのあるスラブ」のフリーリストから、ブロックを1つ取り出す

どちらも O(1) で、プールと同じくポインタの付け替えだけで済みます。

## 15.2 サイズクラスの設計と内部断片化のトレードオフ

### クラスの刻み方

サイズクラスを細かく刻むほど、切り上げによる無駄（内部断片化）は減りますが、クラスの数が増えます。クラスが多いと、それぞれのクラスのスラブが中途半端に使われたまま残りやすくなり、かえってメモリが無駄になります。

本書では、次の 24 個のクラスを使います。

| 範囲 | 刻み | クラス |
|---|---|---|
| 16〜128 | 16 | 16, 32, 48, 64, 80, 96, 112, 128 |
| 129〜256 | 32 | 160, 192, 224, 256 |
| 257〜512 | 64 | 320, 384, 448, 512 |
| 513〜1024 | 128 | 640, 768, 896, 1024 |
| 1025〜2048 | 256 | 1280, 1536, 1792, 2048 |

大きくなるほど刻みを粗くしているのは、**無駄の割合**をそろえるためです。130 バイトの要求が 160 バイトのクラスになると 30 バイト（約 19%）の無駄、1030 バイトの要求が 1280 バイトのクラスになると 250 バイト（約 20%）の無駄です。刻みを大きさに比例させると、無駄の割合の上限がほぼ一定になります。[第13章](chapter13.md)の TLSF の 2 段階の分類と同じ発想です。

### 大きさからクラスを引く表

大きさからクラスを求める計算は、確保のたびに行います。ここに分岐やループがあると遅くなるので、**表を引くだけ**にします。大きさを 16 で割った値（0〜128）を添え字にして、クラスの番号を引く 129 要素の表を作ります。

表は `constexpr` のラムダ式で、**コンパイル時に**作っています。クラスの一覧を変えれば、表も自動的に作り直されます。手で表を書くと、クラスの一覧との食い違いが起きやすいので、計算で作るのが安全です。

## 15.3 スラブ（ページ）単位の管理と空きスラブの返却

### スラブ

各クラスのブロックは、**スラブ**と呼ぶ 64KB のページから切り出します。スラブの先頭 64 バイトにヘッダを置き、残りを同じ大きさのブロックに分けます。

```text
64KB 境界
↓
[ヘッダ 64][ブロック][ブロック][ブロック] ... [ブロック][端数]
```

ヘッダには、スラブのクラス、ブロックの大きさ、使用中のブロックの数、フリーリストなどを記録します。ブロックの管理は[第11章](chapter11.md)のプールとまったく同じで、空きブロックの中につなぎを埋め込み、未使用のブロックは先頭から順に切り出します（遅延初期化）。

### アドレスからスラブを見つける

ここが、サイズクラスアロケータの最も巧妙な点です。**スラブはすべて 64KB 境界に置く**ので、ブロックのアドレスの下位 16 ビットを 0 にすれば、そのブロックが属するスラブのヘッダのアドレスになります。

```cpp
Slab* slab = AlignDown(address, 64 * 1024);
```

これで、解放のときに「このブロックはどのクラスの、どのスラブのものか」が分かります。ブロックごとのヘッダは要りません。[第12章](chapter12.md)や[第13章](chapter13.md)のアロケータが、16 バイトのブロックにも 24 バイトのヘッダとフッタを付けていたのと比べると、小さなブロックでのメモリの効率は大きく違います。

スラブの先頭を 64KB 境界にそろえるために、領域の先頭（ページ境界、4KB）から最初の 64KB 境界までの端数は使いません。最大で 60KB の無駄ですが、領域全体（数十 MB）に比べれば小さなものです。

### スラブのリスト

クラスごとに、「空きブロックのあるスラブ」の双方向リストを持ちます。

- **確保**：リストの先頭のスラブからブロックを取り出す。スラブが満杯になったら、リストから外す。リストが空なら、新しいスラブを用意してリストに入れる
- **解放**：ブロックをスラブのフリーリストに戻す。スラブが満杯だった（リストになかった）なら、リストに戻す

満杯のスラブをリストから外しておくのは、確保のときに満杯のスラブを調べる無駄をなくすためです。リストにあるスラブには必ず空きがあるので、先頭のスラブを見るだけで確保できます。

### 空きスラブの返却

スラブのブロックがすべて解放されて空になったら、そのスラブを**共通の空きスラブのリスト**に返します。返されたスラブは、別のクラスが新しいスラブを必要としたときに使い回されます。たとえば、ロード中に 16 バイトのオブジェクトを大量に作って捨てた後、そのメモリを 1024 バイトのオブジェクトに使えます。スラブを返さないと、一度大量に使ったクラスがメモリを抱え込んだままになります。

ただし、クラスの**最後の1枚**は返しません。1個の確保と解放を繰り返すたびに、スラブを用意しては返す、という無駄な出し入れが起きるのを防ぐためです（ヒステリシス）。

### 解放の安全確認

解放のときは、スラブのヘッダの決まった値（`kMagic`）と、ポインタがブロックの先頭を指していること（ヘッダの外で、ブロックの大きさの倍数の位置）を確かめます。条件を満たさなければ、アサートに失敗し、**何もせずに返ります**。間違ったポインタをフリーリストにつなぐと、スラブのヘッダやほかのブロックを壊してしまうからです。

## 15.4 大きな確保のフォールバック先

2048 バイトを超える確保と、64 バイトを超えるアライメントの確保は、別の領域に置いた TLSF に任せます。大きな確保は回数が少なく、大きさもばらばらなので、TLSF の Good-Fit が向いています。

解放のときは、ポインタがスラブの範囲（スラブを切り出した領域）にあるかどうかで、どちらのアロケータのものかを判断します。範囲の比較1回で済むように、スラブの領域と TLSF の領域を別々の `ArenaRegion` にしています。

### アライメント

ブロックの位置は「スラブの先頭（64KB 境界）+ 64 + 番号 × ブロックの大きさ」です。ブロックの大きさが 16 の倍数なので、どのブロックも 16 バイト境界にそろいます。

16 より大きいアライメント（32 や 64）が要求されたときは、**ブロックの大きさがアライメントの倍数のクラス**を選びます。たとえば 20 バイトを 32 バイト境界で要求されたら、32 バイトのクラスを使います。70 バイトを 64 バイト境界で要求されたら、80 や 96 ではなく 128 バイトのクラスを使います。64 より大きいアライメントは TLSF に任せます。

## 15.5 実装

**`Allocators/include/gmem/SizeClassAllocator.h`**（新規）

```cpp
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
```


**`Allocators/src/SizeClassAllocator.cpp`**（新規）

```cpp
#include "gmem/SizeClassAllocator.h"

#include "gmem/MemoryArena.h"

#include <cstring>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// スラブの構造（64KB、64KB 境界）
//
//   [Slab ヘッダ 64][ブロック][ブロック][ブロック] ... [端数]
//
//   空きブロックのつなぎはブロックの中に埋め込む（第11章のプールと同じ）。
//   まだ一度も使っていないブロックは、先頭から順に切り出す（遅延初期化）。
//------------------------------------------------------------------------------

struct SizeClassAllocator::Slab
{
    static constexpr std::uint32_t kMagic = 0x51AB'C1A5;

    std::uint32_t magic;
    std::uint32_t classIndex;
    std::uint32_t blockSize;
    std::uint32_t capacity;     // このスラブのブロックの数
    std::uint32_t usedBlocks;
    std::uint32_t untouched;    // まだ一度も使っていないブロックの番号の先頭
    void* freeList;             // 解放されたブロックのリスト
    Slab* prev;                 // 同じクラスの「空きのあるスラブ」のリスト
    Slab* next;
    bool inPartialList;
};

namespace {

constexpr std::size_t kSlabHeaderSize = 64;

void* ReadNext(const void* block) noexcept
{
    void* next = nullptr;
    std::memcpy(&next, block, sizeof(next));
    return next;
}

void WriteNext(void* block, void* next) noexcept
{
    std::memcpy(block, &next, sizeof(next));
}

} // namespace

SizeClassAllocator::SizeClassAllocator(ArenaRegion& smallRegion, ArenaRegion& largeRegion) noexcept
    : m_smallRegion(&smallRegion), m_large(largeRegion)
{
    static_assert(sizeof(Slab) <= kSlabHeaderSize);
    // スラブの先頭を 64KB 境界にそろえる。領域の先頭はページ境界（4KB）なので、最初の端数は使わない
    std::byte* begin = smallRegion.Base();
    m_slabBegin = AlignUp(begin, kSlabSize);
    m_slabEnd = begin + AlignDown(smallRegion.Size(), kSlabSize);
    if (m_slabBegin > m_slabEnd)
    {
        m_slabEnd = m_slabBegin;
    }
    m_slabNext = m_slabBegin;
}

//------------------------------------------------------------------------------
// スラブの出し入れ
//------------------------------------------------------------------------------

SizeClassAllocator::Slab* SizeClassAllocator::AcquireSlab(std::uint32_t classIndex) noexcept
{
    std::byte* memory = nullptr;
    if (m_freeSlabs != nullptr)
    {
        // 1. 空になって返されたスラブを使い回す
        Slab* reused = m_freeSlabs;
        m_freeSlabs = reused->next;
        --m_freeSlabCount;
        memory = reinterpret_cast<std::byte*>(reused);
    }
    else if (m_slabNext < m_slabEnd)
    {
        // 2. 領域から新しいスラブを切り出す（OnDemand の領域なら、ここでコミットされる）
        const auto end = static_cast<std::size_t>(m_slabNext + kSlabSize - m_smallRegion->Base());
        if (!m_smallRegion->EnsureCommitted(end))
        {
            return nullptr;
        }
        memory = m_slabNext;
        m_slabNext += kSlabSize;
        ++m_slabCount;
    }
    else
    {
        return nullptr;
    }

    const std::uint32_t blockSize = kClassSizes[classIndex];
    auto* slab = ::new (memory) Slab{
        .magic = Slab::kMagic,
        .classIndex = classIndex,
        .blockSize = blockSize,
        .capacity = static_cast<std::uint32_t>((kSlabSize - kSlabHeaderSize) / blockSize),
        .usedBlocks = 0,
        .untouched = 0,
        .freeList = nullptr,
        .prev = nullptr,
        .next = nullptr,
        .inPartialList = false,
    };
    ++m_classSlabs[classIndex];
    return slab;
}

void SizeClassAllocator::ReleaseSlab(Slab* slab) noexcept
{
    --m_classSlabs[slab->classIndex];
    DebugFill(slab, kSlabSize, kFreedFill);
    slab->magic = 0;
    slab->next = m_freeSlabs;
    m_freeSlabs = slab;
    ++m_freeSlabCount;
}

void SizeClassAllocator::LinkPartial(Slab* slab) noexcept
{
    Slab*& head = m_partial[slab->classIndex];
    slab->prev = nullptr;
    slab->next = head;
    if (head != nullptr)
    {
        head->prev = slab;
    }
    head = slab;
    slab->inPartialList = true;
}

void SizeClassAllocator::UnlinkPartial(Slab* slab) noexcept
{
    if (slab->prev != nullptr)
    {
        slab->prev->next = slab->next;
    }
    else
    {
        m_partial[slab->classIndex] = slab->next;
    }
    if (slab->next != nullptr)
    {
        slab->next->prev = slab->prev;
    }
    slab->inPartialList = false;
}

SizeClassAllocator::Slab* SizeClassAllocator::SlabOf(const void* ptr) const noexcept
{
    // ブロックのアドレスを 64KB に切り下げれば、スラブのヘッダの位置になる
    const auto address = AlignDown(ToAddress(ptr), kSlabSize);
    return std::launder(reinterpret_cast<Slab*>(m_slabBegin + (address - ToAddress(m_slabBegin))));
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

void* SizeClassAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0)
    {
        return nullptr;
    }
    if (size <= kMaxSmallSize && alignment <= kMaxSmallAlignment)
    {
        std::uint32_t classIndex = ClassIndexFor(size);
        if (alignment > 16)
        {
            // ブロックの位置は「スラブの先頭 + 64 + 番号 × ブロックの大きさ」なので、
            // ブロックの大きさが alignment の倍数のクラスを選べば、そろう
            while (classIndex < kClassCount && kClassSizes[classIndex] % alignment != 0)
            {
                ++classIndex;
            }
        }
        if (classIndex < kClassCount)
        {
            void* ptr = AllocateSmall(classIndex);
            if (ptr != nullptr)
            {
                DebugFill(ptr, size, kAllocatedFill);
            }
            return ptr;
        }
    }
    return m_large.Allocate(size, alignment);
}

void* SizeClassAllocator::AllocateSmall(std::uint32_t classIndex) noexcept
{
    Slab* slab = m_partial[classIndex];
    if (slab == nullptr)
    {
        slab = AcquireSlab(classIndex);
        if (slab == nullptr)
        {
            return nullptr;
        }
        LinkPartial(slab);
    }

    void* block = nullptr;
    if (slab->freeList != nullptr)
    {
        block = slab->freeList;
        slab->freeList = ReadNext(block);
    }
    else
    {
        block = reinterpret_cast<std::byte*>(slab) + kSlabHeaderSize +
                static_cast<std::size_t>(slab->untouched) * slab->blockSize;
        ++slab->untouched;
    }

    ++slab->usedBlocks;
    ++m_usedBlocks[classIndex];
    // 満杯になったスラブは、空きのあるスラブのリストから外す
    if (slab->usedBlocks == slab->capacity)
    {
        UnlinkPartial(slab);
    }
    return block;
}

void SizeClassAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    if (!IsInRange(ptr, m_slabBegin, static_cast<std::size_t>(m_slabNext - m_slabBegin)))
    {
        // スラブの範囲外なら、大きな確保（TLSF）
        m_large.Deallocate(ptr);
        return;
    }

    Slab* slab = SlabOf(ptr);
    const std::uintptr_t offset = ToAddress(ptr) - ToAddress(slab);
    if (slab->magic != Slab::kMagic || slab->usedBlocks == 0 || offset < kSlabHeaderSize ||
        (offset - kSlabHeaderSize) % slab->blockSize != 0) [[unlikely]]
    {
        // 解放してしまうとスラブのヘッダやフリーリストが壊れるので、何もしない
        GMEM_ASSERT(false, "このアロケータが確保したブロックの先頭ではないか、スラブが壊れています");
        return;
    }

    DebugFill(ptr, slab->blockSize, kFreedFill);
    WriteNext(ptr, slab->freeList);
    slab->freeList = ptr;
    --slab->usedBlocks;
    --m_usedBlocks[slab->classIndex];

    if (!slab->inPartialList)
    {
        LinkPartial(slab); // 満杯だったスラブに空きができた
    }
    // 空になったスラブは、同じクラスに他の空きのあるスラブがあれば返す。
    // 最後の1枚は残しておき、確保と解放の繰り返しでスラブを出し入れし続けるのを防ぐ
    if (slab->usedBlocks == 0 && (slab->prev != nullptr || slab->next != nullptr))
    {
        UnlinkPartial(slab);
        ReleaseSlab(slab);
    }
}

bool SizeClassAllocator::Owns(const void* ptr) const noexcept
{
    if (IsInRange(ptr, m_slabBegin, static_cast<std::size_t>(m_slabNext - m_slabBegin)))
    {
        const Slab* slab = SlabOf(ptr);
        return slab->magic == Slab::kMagic &&
               ToAddress(ptr) >= ToAddress(slab) + kSlabHeaderSize;
    }
    return m_large.Owns(ptr);
}

SizeClassAllocator::ClassStats SizeClassAllocator::GetClassStats(std::uint32_t classIndex) const noexcept
{
    return {kClassSizes[classIndex], m_usedBlocks[classIndex], m_classSlabs[classIndex]};
}

} // namespace gmem
```


`SizeClassAllocator` は、TLSF のオブジェクトを中に持ち、スラブのリストへのポインタも持つので、コピーもムーブもできないクラスにしました。

## 15.6 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -46,12 +46,13 @@
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
+    <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
@@ -65,12 +66,13 @@
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
+    <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -50,12 +50,13 @@
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
+    <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
```


### テストコード

**`Tests/SizeClassAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::SizeClassAllocator;

static_assert(gmem::Allocator<SizeClassAllocator>);
static_assert(gmem::OwningAllocator<SizeClassAllocator>);

// 大きさからクラスへの対応（コンパイル時に確かめる）
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(1)] == 16);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(16)] == 16);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(17)] == 32);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(129)] == 160);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(1000)] == 1024);
static_assert(SizeClassAllocator::kClassSizes[SizeClassAllocator::ClassIndexFor(2048)] == 2048);

TEST(SizeClassMappingTest, EverySizeMapsToSmallestFittingClass)
{
    for (std::size_t size = 1; size <= SizeClassAllocator::kMaxSmallSize; ++size)
    {
        const auto index = SizeClassAllocator::ClassIndexFor(size);
        ASSERT_GE(SizeClassAllocator::kClassSizes[index], size) << size;
        if (index > 0)
        {
            ASSERT_LT(SizeClassAllocator::kClassSizes[index - 1], size) << size; // 1つ小さいクラスには入らない
        }
    }
}

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct SizeClassEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096; // 64 を超えるアライメントは TLSF に任される
    static constexpr std::size_t kCapacity = 1_MiB;    // 大きな確保（1KB は小さな確保）の目安

    SizeClassEnv()
    {
        (void)arena.Initialize({.reserveSize = 8_MiB});
        small = *arena.CreateRegion(
            {.name = "Small", .size = kCapacity, .commitPolicy = gmem::CommitPolicy::OnDemand});
        large = *arena.CreateRegion({.name = "Large", .size = 1_MiB});
        allocator.emplace(*small, *large);
    }

    SizeClassAllocator& Get()
    {
        return *allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* small = nullptr;
    gmem::ArenaRegion* large = nullptr;
    std::optional<SizeClassAllocator> allocator; // コピーもムーブもできないので、後から作る
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(SizeClass, AllocatorConformanceTest, ::testing::Types<SizeClassEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// サイズクラス固有のテスト
//------------------------------------------------------------------------------

namespace {

class SizeClassAllocatorTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 16_MiB}).has_value());
        m_small = *m_arena.CreateRegion(
            {.name = "Small", .size = 2_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        m_large = *m_arena.CreateRegion({.name = "Large", .size = 1_MiB});
        m_allocator.emplace(*m_small, *m_large);
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_small = nullptr;
    gmem::ArenaRegion* m_large = nullptr;
    std::optional<SizeClassAllocator> m_allocator;
};

} // namespace

TEST_F(SizeClassAllocatorTest, SameClassBlocksAreContiguousInOneSlab)
{
    auto* a = static_cast<std::byte*>(m_allocator->Allocate(40)); // 48 バイトのクラス
    auto* b = static_cast<std::byte*>(m_allocator->Allocate(48));
    auto* c = static_cast<std::byte*>(m_allocator->Allocate(33));

    EXPECT_EQ(b - a, 48);
    EXPECT_EQ(c - b, 48);
    EXPECT_TRUE(gmem::IsAligned(a - 64, SizeClassAllocator::kSlabSize)); // スラブの先頭 + ヘッダ 64 バイト
    EXPECT_EQ(m_allocator->SlabCount(), 1u);
}

TEST_F(SizeClassAllocatorTest, DifferentClassesUseDifferentSlabs)
{
    void* small = m_allocator->Allocate(16);
    void* medium = m_allocator->Allocate(500);
    EXPECT_NE(gmem::AlignDown(gmem::ToAddress(small), SizeClassAllocator::kSlabSize),
              gmem::AlignDown(gmem::ToAddress(medium), SizeClassAllocator::kSlabSize));
    EXPECT_EQ(m_allocator->SlabCount(), 2u);
    EXPECT_EQ(m_allocator->GetClassStats(SizeClassAllocator::ClassIndexFor(500)).usedBlocks, 1u);
}

TEST_F(SizeClassAllocatorTest, SlabsAreCommittedOnDemand)
{
    EXPECT_EQ(m_small->CommittedSize(), 0u);
    ASSERT_NE(m_allocator->Allocate(64), nullptr);
    EXPECT_GE(m_small->CommittedSize(), SizeClassAllocator::kSlabSize);
    EXPECT_LE(m_small->CommittedSize(), 2 * SizeClassAllocator::kSlabSize); // 最初の端数の分を含む
}

TEST_F(SizeClassAllocatorTest, EmptySlabIsReturnedButLastOneIsKept)
{
    // 16 バイトのクラスで、スラブ 2 枚以上分を確保する
    const std::size_t perSlab = (SizeClassAllocator::kSlabSize - 64) / 16;
    std::vector<void*> blocks;
    for (std::size_t i = 0; i < perSlab + 10; ++i)
    {
        blocks.push_back(m_allocator->Allocate(16));
    }
    const auto classIndex = SizeClassAllocator::ClassIndexFor(16);
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).slabs, 2u);

    for (void* p : blocks)
    {
        m_allocator->Deallocate(p);
    }
    // 1 枚は返され、最後の 1 枚は次の確保のために残る
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).slabs, 1u);
    EXPECT_EQ(m_allocator->FreeSlabCount(), 1u);
    EXPECT_EQ(m_allocator->GetClassStats(classIndex).usedBlocks, 0u);

    // 返されたスラブは、別のクラスで使い回される
    ASSERT_NE(m_allocator->Allocate(1000), nullptr);
    EXPECT_EQ(m_allocator->FreeSlabCount(), 0u);
}

TEST_F(SizeClassAllocatorTest, LargeRequestsGoToTlsf)
{
    void* large = m_allocator->Allocate(10'000);
    ASSERT_NE(large, nullptr);
    EXPECT_TRUE(m_large->Contains(large));
    EXPECT_FALSE(m_small->Contains(large));
    EXPECT_TRUE(m_allocator->Owns(large));
    m_allocator->Deallocate(large);
    EXPECT_EQ(m_allocator->LargeAllocator().GetStats().usedBlocks, 0u);
}

TEST_F(SizeClassAllocatorTest, AlignedSmallRequests)
{
    void* a32 = m_allocator->Allocate(20, 32); // 32 の倍数のクラス（32）
    void* a64 = m_allocator->Allocate(70, 64); // 64 の倍数のクラス（128）
    void* a256 = m_allocator->Allocate(20, 256); // 64 を超えるアライメントは TLSF
    EXPECT_TRUE(gmem::IsAligned(a32, 32));
    EXPECT_TRUE(gmem::IsAligned(a64, 64));
    EXPECT_TRUE(gmem::IsAligned(a256, 256));
    EXPECT_TRUE(m_small->Contains(a32));
    EXPECT_TRUE(m_large->Contains(a256));
}

TEST_F(SizeClassAllocatorTest, ForeignPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* p = m_allocator->Allocate(64);
    m_allocator->Deallocate(p);
    m_allocator->Deallocate(m_allocator->Allocate(64)); // スラブを 1 枚使ったままにしておく

    gmem::test::ScopedAssertCatcher catcher;
    // スラブの範囲内でも、ヘッダの中はブロックではない
    auto* slabHeader = reinterpret_cast<std::byte*>(gmem::AlignDown(gmem::ToAddress(p), SizeClassAllocator::kSlabSize));
    m_allocator->Deallocate(slabHeader + 8);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator->GetClassStats(SizeClassAllocator::ClassIndexFor(64)).usedBlocks, 0u); // 何も変わらない
}

TEST_F(SizeClassAllocatorTest, RandomStress)
{
    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(99);

    for (std::uint32_t step = 0; step < 50'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = rng() % 20 == 0 ? 2049 + rng() % 8000 : 1 + rng() % 2048;
            void* p = m_allocator->Allocate(size);
            if (p != nullptr)
            {
                gmem::test::FillPattern(p, size, step);
                live.push_back({p, size, step});
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(live[index].ptr, live[index].size, live[index].seed)) << step;
            m_allocator->Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }
    }
    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        m_allocator->Deallocate(block.ptr);
    }
    for (std::uint32_t i = 0; i < SizeClassAllocator::kClassCount; ++i)
    {
        EXPECT_EQ(m_allocator->GetClassStats(i).usedBlocks, 0u);
        EXPECT_LE(m_allocator->GetClassStats(i).slabs, 1u); // 空のスラブは各クラス 1 枚まで
    }
    EXPECT_TRUE(m_allocator->LargeAllocator().Validate());
}
```


`SizeClassAllocator` はムーブできないので、環境クラスやフィクスチャでは `std::optional` に入れておき、領域を作った後で `emplace` で作っています。

| テスト | 確かめること |
|---|---|
| `EverySizeMapsToSmallestFittingClass` | 1〜2048 のすべての大きさが、入れられる最小のクラスに対応する |
| `SameClassBlocksAreContiguousInOneSlab` | 同じクラスのブロックは、1枚のスラブの中に隙間なく並ぶ。最初のブロックはスラブの先頭 + 64 |
| `SlabsAreCommittedOnDemand` | スラブは使うときに初めてコミットされる |
| `EmptySlabIsReturnedButLastOneIsKept` | 空になったスラブは返され、最後の1枚は残る。返されたスラブは別のクラスで使い回される |
| `LargeRequestsGoToTlsf` | 2048 バイトを超える確保は TLSF の領域から確保される |
| `AlignedSmallRequests` | 32、64 バイト境界の小さな確保は、大きさが倍数のクラスでそろう |
| `ForeignPointerAsserts` | スラブのヘッダの中を指すポインタの解放は、アサートに失敗し、何も変えない |
| `RandomStress` | 小さな確保と大きな確保を混ぜた 5 万回の操作で、中身が壊れない |

## 15.7 ベンチマーク

**`Benchmarks/SizeClassAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <optional>

using namespace gmem::literals;

namespace {

struct SizeClassEnv
{
    SizeClassEnv()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        allocator.emplace(*small, *large);
    }

    gmem::SizeClassAllocator& Get()
    {
        return *allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* small = nullptr;
    gmem::ArenaRegion* large = nullptr;
    std::optional<gmem::SizeClassAllocator> allocator;
};

struct TlsfCompareEnv
{
    TlsfCompareEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Tlsf", .size = 64_MiB, .prefault = true});
        allocator = gmem::TlsfAllocator(*region);
    }

    gmem::TlsfAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::TlsfAllocator allocator;
};

// トレースを再生し、確保の合計に対する「実際に使ったメモリ」（ブロックの大きさ）の割合を測る
void BM_SizeClassWaste(benchmark::State& state)
{
    static const auto trace = gmem::bench::MakeGameLikeTrace();
    std::size_t requested = 0;
    std::size_t reserved = 0;
    for (auto _ : state)
    {
        for (const auto& op : trace)
        {
            if (op.kind == gmem::bench::AllocationOp::Kind::Allocate)
            {
                requested += op.size;
                reserved += op.size <= gmem::SizeClassAllocator::kMaxSmallSize
                                ? gmem::SizeClassAllocator::kClassSizes[gmem::SizeClassAllocator::ClassIndexFor(op.size)]
                                : op.size + 24; // 大きな確保は TLSF（ヘッダとフッタの 24 バイト）
            }
        }
    }
    state.counters["waste%"] = 100.0 * static_cast<double>(reserved - requested) / static_cast<double>(reserved);
}

} // namespace

using gmem::bench::BM_ListTraversal;
using gmem::bench::BM_TraceLatency;
using gmem::bench::MallocEnv;

GMEM_ALLOCATOR_BENCHMARKS(SizeClassEnv);
BENCHMARK_TEMPLATE(BM_TraceLatency, SizeClassEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_TraceLatency, TlsfCompareEnv)->Unit(benchmark::kMillisecond)->Iterations(20);
BENCHMARK_TEMPLATE(BM_ListTraversal, SizeClassEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_ListTraversal, TlsfCompareEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_SizeClassWaste)->Iterations(1);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -48,12 +48,13 @@
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
+    <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
     <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="(<SizeClassEnv>|<TlsfCompareEnv>|SizeClassWaste|(AllocDealloc|Batch_LIFO|Batch_FIFO|GameLikeTrace)<(MallocEnv|TlsfEnv)>)" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| ベンチマーク | `malloc` | TLSF | サイズクラス |
|---|---|---|---|
| `BM_AllocDealloc/64` | 22.5 ns | 13.0 ns | **4.2 ns** |
| `BM_AllocDealloc/4096`（TLSF に任される） | 23.1 ns | 14.0 ns | 14.1 ns |
| `BM_Batch_LIFO/1000` | 28.6 µs | 13.1 µs | **4.3 µs** |
| `BM_Batch_FIFO/1000` | 29.5 µs | 13.0 µs | **4.6 µs** |
| `BM_GameLikeTrace` | 2,607 µs | 1,594 µs | **739 µs** |
| `BM_TraceLatency` p50 / p99 / p99.9 | ― | 20 / 48 / 67 ns | 9 / 45 / 64 ns |
| `BM_ListTraversal/200000`（たどる時間） | ― | 687 µs | 378 µs |

ゲームらしいトレースでの切り上げの無駄（ブロックの大きさの合計に対する、切り上げた分の割合）は **2.5%** でした（`BM_SizeClassWaste`）。

### 結果の読み方

**小さな確保は、プールとほぼ同じ速さ。** 64 バイトの確保と解放の組は約 4ns で、[第11章](chapter11.md)のプールとほぼ同じです。大きさからクラスを引く処理が1回増えるだけだからです。4096 バイトの確保は TLSF に任されるので、TLSF と同じ速さになります。

**ゲームらしいトレースでは、TLSF の 2 倍以上、`malloc` の 3.5 倍速い。** 本書の汎用アロケータの中で最も速い結果です。確保の 90% 以上がスラブで処理されるからです。

**確保した後のアクセスも速い。** `BM_ListTraversal` では、TLSF の約 1.8 倍の速さでリストをたどれました。同じクラスのオブジェクトが同じスラブにまとまり、ブロックの間にヘッダもないので、キャッシュに無駄なく載ります。TLSF では、64 バイトのノードごとに 24 バイトのヘッダとフッタが挟まり、ノードの間隔が広がります。

**メモリの無駄は小さい。** 切り上げの無駄は全体で 2.5% でした。小さな確保だけを見れば 1 割前後の無駄がありますが、確保されるバイト数の大半は大きな確保（TLSF）が占めているので、全体では小さくなります。ただし、この値にはスラブの使い残し（中途半端に使われたスラブの空きブロック）は含まれていません。クラスが多く、それぞれの使用量が少ない場合は、スラブの使い残しのほうが大きな無駄になることがあります。

## 15.8 使いどころ

サイズクラスアロケータは、**ゲームの汎用ヒープの第一候補**です。

| 場面 | 理由 |
|---|---|
| 小さなオブジェクトが大半を占める汎用の確保 | 小さな確保がプール並みに速く、ブロックごとのヘッダもない |
| 型ごとにプールを用意するほどではない、さまざまな小さなオブジェクト | 大きさが近いものは同じクラスで共有される |
| `std::pmr` のコンテナのメモリ（[第24章](chapter24.md)） | ノードの確保（`std::map`、`std::list`）は小さく大量 |

TLSF と比べた欠点もあります。

- **スラブの使い残し。** あるクラスで一度に大量に確保して少しだけ残すと、ほとんど空のスラブがいくつも残ります（最後の1ブロックが残っている限り返せない）
- **二重解放を検出できない。** ブロックごとの状態を持たないので、プールと同じく二重解放は検出できません。スラブのヘッダの確認で、明らかに間違ったポインタだけを弾きます
- **スレッドセーフではない。** 複数のスレッドから使うには、[第21章](chapter21.md)のスレッドローカルキャッシュと組み合わせるのが定番です。jemalloc や mimalloc も、サイズクラスとスレッドごとのキャッシュを組み合わせています

## まとめ

- サイズクラスアロケータは、大きさごとのプールを束ね、小さな確保をクラスに切り上げて扱う。大きな確保は TLSF に任せる
- クラスの刻みを大きさに比例させて、切り上げの無駄の割合をそろえた。大きさからクラスへの表は、コンパイル時に計算で作る
- スラブを 64KB 境界に置くことで、ブロックのアドレスを切り下げるだけでスラブのヘッダが分かる。ブロックごとのヘッダは要らない
- 空になったスラブは共通のリストに返し、別のクラスで使い回す。クラスの最後の1枚は残して、出し入れの繰り返しを防ぐ
- 小さな確保と解放は約 4ns。ゲームらしいトレースで `malloc` の約 3.5 倍、TLSF の 2 倍以上速く、確保した後のアクセスも速かった
