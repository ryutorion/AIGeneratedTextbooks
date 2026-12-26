# 第14章 バディアロケータ

[← 前章：TLSF アロケータ](chapter13.md) ｜ [目次へ戻る](README.md) ｜ [次章：サイズクラス（スラブ）アロケータ →](chapter15.md)

**バディアロケータ**（buddy allocator）は、1960 年代から使われている古典的なアロケータです。Linux カーネルの物理ページの管理にも使われています。メモリを 2 のべき乗の大きさのブロックに分け、半分ずつに分割したり、元に戻したりして管理します。

バディアロケータには、他のアロケータにない2つの性質があります。

1. **ブロックが、自分の大きさの倍数の位置に置かれる。** 64KB のブロックは必ず 64KB 境界に、1MB のブロックは必ず 1MB 境界に置かれます。大きなアライメントを要求するデータ（GPU のテクスチャ、仮想メモリのページなど）に向いています
2. **結合の相手がビット演算1つで分かる。** 空きブロックの結合が単純で速く、外部断片化が起きにくい

その代わり、要求は 2 のべき乗に切り上げられるので、**内部断片化**が大きくなります。本章では、バディアロケータを「管理するメモリに一切触れない」形で実装し、GPU のメモリのような、CPU から直接触れない資源も管理できるようにします。

## 14.1 原理：2のべき乗による分割と結合

### 分割

最初は、全体が1つの大きなブロックです。要求が来ると、要求を入れられる最小の 2 のべき乗の大きさになるまで、ブロックを**半分ずつに分割**します。分割した後半は、空きブロックとして取っておきます。

```text
1024 バイトのメモリから 100 バイトを確保する（128 バイトのブロックが必要）

[                         1024                         ]
[          512           ][          512 (空き)          ]
[    256    ][256 (空き)  ][          512 (空き)          ]
[128 ][128空][256 (空き)  ][          512 (空き)          ]
 ↑ これを使う
```

### バディと結合

分割で生まれた2つの半分を、互いの**バディ**（相方）と呼びます。ブロックを解放するとき、バディも空いていれば、2つを結合して元の大きさのブロックに戻します。結合したブロックのバディも空いていれば、さらに結合します。

```text
[128 ][128空][256 (空き)  ][          512 (空き)          ]
 ↑ 解放する

[  256 (結合)][256 (空き)  ][          512 (空き)          ]
[          512 (結合)       ][          512 (空き)          ]
[                         1024 (結合)                    ]
```

### バディの位置はビット演算で分かる

バディアロケータの美しいところは、バディの位置の計算です。最小ブロックを単位とした番号（index）で考えると、大きさ 2^k のブロックの番号は必ず 2^k の倍数になっています。そして、そのバディの番号は、

```cpp
buddy = index ^ (1 << k); // k ビット目を反転する
```

で求まります。たとえば、大きさ 2^2 = 4 のブロックで、番号 8（`0b1000`）のバディは 12（`0b1100`）、番号 12 のバディは 8 です。ビットの反転1つで、前のブロックか後ろのブロックかを区別せずに相方が見つかります。[第12章](chapter12.md)の境界タグのようなフッタは要りません。

### 結合できるのはバディだけ

注意すべき点は、**隣り合っていても、バディでなければ結合できない**ことです。

```text
[64 使用中][64 空き][128 空き][256 ...]
             ↑        ↑
          番号 1     番号 2〜3
```

番号 1 の 64 バイトと番号 2 の 128 バイトは隣り合っていますが、番号 1 のバディは番号 0、番号 2（大きさ 2）のバディは番号 0 です。結合すると 2 のべき乗の大きさにならないので、この2つは結合しません。これがバディアロケータで外部断片化が完全にはなくならない理由です。

## 14.2 管理情報をメモリの外に置く

### サイドテーブル

これまでのアロケータは、ヘッダ、フッタ、フリーリストのつなぎを、**管理するメモリの中**に書き込んでいました。この方法は管理情報のための追加のメモリが要らないので効率的ですが、管理するメモリに CPU から書き込めることが前提です。

ゲームエンジンでは、CPU から直接触れない資源を管理したいことがあります。

- **GPU のメモリ**：Direct3D 12 や Vulkan では、大きな GPU のヒープを確保し、その中の領域をエンジンが自分で割り当てます。ヒープは CPU から読み書きできないことが多い
- **ファイルの中の領域**：パッケージファイルやストリーミング用のキャッシュファイルの中の、空き領域を管理する
- **書き込みたくないメモリ**：書き込むとページがコミットされてしまう、予約だけのアドレス空間など

そこで本章のバディアロケータは、管理情報をすべて、管理するメモリとは別の領域（**サイドテーブル**）に置きます。最小ブロックごとに次の情報を持ちます。

| 情報 | 大きさ | 意味 |
|---|---|---|
| 状態 | 1 バイト | ブロックの先頭でない／空きブロックの先頭（order + 1）／使用中のブロックの先頭（0x80 + order） |
| `next` | 4 バイト | 空きリストの次のブロックの番号 |
| `prev` | 4 バイト | 空きリストの前のブロックの番号 |

最小ブロック1つあたり 9 バイトです。最小ブロックを 64 バイトにすると管理情報は約 14% になりますが、GPU のメモリのように最小ブロックを 64KB にすれば、1GB を管理するサイドテーブルは約 144KB で済みます。

フリーリストのつなぎを、[第11章](chapter11.md)の `HandlePool` と同じく、ポインタではなく 32 ビットの**番号**にしたのも、管理するメモリがどこにあるかに依存しないためです。

### オフセットで管理する

サイドテーブルにすれば、アロケータはメモリのアドレスを知る必要すらありません。本章の `BuddyAllocator` は、`[0, Capacity())` の**オフセット**だけを管理します。確保は「オフセットを返す」、解放は「オフセットを受け取る」操作です。

```cpp
gmem::BuddyAllocator vram(1_GiB, 64_KiB, metadata.data(), metadata.size());
const std::uint64_t offset = vram.AllocateOffset(64_MiB); // GPU のヒープの中の位置
CreatePlacedResource(gpuHeap, offset, ...);                // GPU の API にオフセットを渡す
```

普通のメモリを管理したいときは、オフセットにメモリの先頭のアドレスを足すだけの薄いラッパ `BuddyHeap` を使います。`BuddyHeap` は `Allocator` concept を満たすので、これまでのアロケータと同じように使え、共通テストと共通ベンチマークにもそのまま載せられます。

## 14.3 実装

**`Allocators/include/gmem/BuddyAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// BuddyAllocator
//   [0, Capacity()) の「オフセット」を、2 のべき乗の大きさのブロックに分けて管理するアロケータ。
//   - ブロックの大きさは minBlockSize × 2^order。要求は 2 のべき乗に切り上げる
//   - 大きなブロックを半分ずつに分割し、解放したら「相方」（バディ）と再び結合する
//   - 確保も解放も O(log n)（分割と結合の回数は order の数まで）
//   管理情報はすべて別の領域（サイドテーブル）に置き、管理するメモリには一切触れない。
//   そのため、GPU のメモリやファイルの中の領域など、CPU から直接触れない資源も管理できる。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class BuddyAllocator
{
public:
    static constexpr std::uint64_t kInvalidOffset = ~std::uint64_t{0};
    static constexpr std::uint32_t kMaxOrderCount = 32;

    // capacity と minBlockSize に必要なサイドテーブルの大きさ（バイト）
    [[nodiscard]] static std::size_t MetadataSize(std::size_t capacity, std::size_t minBlockSize) noexcept;

    BuddyAllocator() noexcept = default;

    // capacity バイトのオフセットを管理する。capacity は minBlockSize × 2 のべき乗に切り下げる。
    // minBlockSize は 2 のべき乗。metadata は MetadataSize() バイト以上で、アロケータより長く生きること
    BuddyAllocator(std::size_t capacity, std::size_t minBlockSize, void* metadata, std::size_t metadataSize) noexcept;

    BuddyAllocator(BuddyAllocator&& other) noexcept;
    BuddyAllocator& operator=(BuddyAllocator&& other) noexcept;
    BuddyAllocator(const BuddyAllocator&) = delete;
    BuddyAllocator& operator=(const BuddyAllocator&) = delete;

    // size バイト以上で、オフセットが alignment の倍数のブロックを確保する。失敗したら kInvalidOffset
    [[nodiscard]] std::uint64_t AllocateOffset(std::size_t size, std::size_t alignment = 1) noexcept;

    // AllocateOffset が返したオフセットのブロックを解放する
    void DeallocateOffset(std::uint64_t offset) noexcept;

    // 確保中のブロックの、実際の大きさ（要求を 2 のべき乗に切り上げたもの）。確保中でなければ 0
    [[nodiscard]] std::size_t BlockSizeOf(std::uint64_t offset) const noexcept;

    void Reset() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_minBlockSize << m_maxOrder;
    }

    [[nodiscard]] std::size_t MinBlockSize() const noexcept
    {
        return m_minBlockSize;
    }

    [[nodiscard]] std::size_t FreeBytes() const noexcept
    {
        return m_freeBytes;
    }

    // 最も大きい空きブロックの大きさ。O(1)
    [[nodiscard]] std::size_t LargestFreeBlock() const noexcept
    {
        return m_nonEmptyOrders == 0 ? 0 : m_minBlockSize << (std::bit_width(m_nonEmptyOrders) - 1);
    }

    // order の空きブロックの数（テストと統計用）。O(その数)
    [[nodiscard]] std::size_t FreeBlockCount(std::uint32_t order) const noexcept;

    // 内部の構造が正しいかを確かめる（テスト用）
    [[nodiscard]] bool Validate() const noexcept;

    // size バイトを入れるのに必要なブロックの order
    [[nodiscard]] std::uint32_t OrderFor(std::size_t size) const noexcept
    {
        const std::size_t blocks = (size + m_minBlockSize - 1) / m_minBlockSize;
        return blocks <= 1 ? 0u : static_cast<std::uint32_t>(std::bit_width(blocks - 1));
    }

private:
    static constexpr std::uint32_t kNil = 0xFFFF'FFFF;
    static constexpr std::uint8_t kNotStart = 0;    // ブロックの先頭ではない
    static constexpr std::uint8_t kUsedFlag = 0x80; // 確保中のブロックの先頭（下位ビットが order）
    // 空きブロックの先頭は order + 1（1 〜 32）

    void PushFree(std::uint32_t index, std::uint32_t order) noexcept;
    void RemoveFree(std::uint32_t index, std::uint32_t order) noexcept;

    // サイドテーブル：最小ブロックごとに、状態（1 バイト）と空きリストのつなぎ（4 バイト × 2）
    std::uint8_t* m_state = nullptr;
    std::uint32_t* m_next = nullptr;
    std::uint32_t* m_prev = nullptr;

    std::size_t m_minBlockSize = 0;
    std::uint32_t m_maxOrder = 0;      // 全体が1つのブロックのときの order
    std::uint32_t m_nonEmptyOrders = 0; // ビット order：その order の空きリストが空でない
    std::uint32_t m_heads[kMaxOrderCount + 1]{};
    std::size_t m_freeBytes = 0;
};

//------------------------------------------------------------------------------
// BuddyHeap
//   BuddyAllocator のオフセットを、実際のメモリのポインタに変換するアロケータ（Allocator concept を満たす）。
//   ブロックの先頭は、ブロックの大きさ（とメモリの先頭のアライメント）の倍数にそろう。
//------------------------------------------------------------------------------

class BuddyHeap
{
public:
    BuddyHeap() noexcept = default;

    // memory を管理する。metadata は BuddyAllocator::MetadataSize(size, minBlockSize) バイト以上
    BuddyHeap(void* memory, std::size_t size, std::size_t minBlockSize, void* metadata,
              std::size_t metadataSize) noexcept
        : m_base(static_cast<std::byte*>(memory)), m_buddy(size, minBlockSize, metadata, metadataSize)
    {
    }

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        // ブロックの先頭のアドレスがそろうのは、メモリの先頭のアライメントまで
        GMEM_ASSERT(IsAligned(m_base, std::min(alignment, m_buddy.Capacity())) || size == 0,
                    "メモリの先頭のアライメントより大きいアライメントには対応できません");
        if (size == 0)
        {
            return nullptr;
        }
        const std::uint64_t offset = m_buddy.AllocateOffset(size, alignment);
        if (offset == BuddyAllocator::kInvalidOffset)
        {
            return nullptr;
        }
        void* ptr = m_base + offset;
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");
        const auto offset = static_cast<std::uint64_t>(static_cast<std::byte*>(ptr) - m_base);
        DebugFill(ptr, m_buddy.BlockSizeOf(offset), kFreedFill);
        m_buddy.DeallocateOffset(offset);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_buddy.Capacity());
    }

    void Reset() noexcept
    {
        m_buddy.Reset();
    }

    [[nodiscard]] BuddyAllocator& Buddy() noexcept
    {
        return m_buddy;
    }

    [[nodiscard]] const BuddyAllocator& Buddy() const noexcept
    {
        return m_buddy;
    }

private:
    std::byte* m_base = nullptr;
    BuddyAllocator m_buddy;
};

} // namespace gmem
```


**`Allocators/src/BuddyAllocator.cpp`**（新規）

```cpp
#include "gmem/BuddyAllocator.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ブロックの番号（index）は、最小ブロックを単位にしたオフセット（offset / minBlockSize）。
// order k のブロックは 2^k 個の最小ブロックからなり、その index は 2^k の倍数になる。
// 相方（バディ）の index は index ^ 2^k で求まる。
//------------------------------------------------------------------------------

namespace {

std::size_t BlockCountFor(std::size_t capacity, std::size_t minBlockSize) noexcept
{
    if (minBlockSize == 0 || capacity < minBlockSize)
    {
        return 0;
    }
    return std::bit_floor(capacity / minBlockSize); // 2 のべき乗に切り下げる
}

} // namespace

std::size_t BuddyAllocator::MetadataSize(std::size_t capacity, std::size_t minBlockSize) noexcept
{
    const std::size_t count = BlockCountFor(capacity, minBlockSize);
    // next と prev（4 バイト × 2）を先に置き、状態（1 バイト）を後ろに置く
    return count * (2 * sizeof(std::uint32_t) + sizeof(std::uint8_t));
}

BuddyAllocator::BuddyAllocator(std::size_t capacity, std::size_t minBlockSize, void* metadata,
                               std::size_t metadataSize) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(minBlockSize), "minBlockSize は 2 のべき乗であること");
    const std::size_t count = BlockCountFor(capacity, minBlockSize);
    if (count == 0 || count > kNil || metadataSize < MetadataSize(capacity, minBlockSize) ||
        !IsAligned(metadata, alignof(std::uint32_t)))
    {
        GMEM_ASSERT(count == 0, "サイドテーブルが足りないか、そろっていません");
        return;
    }

    m_minBlockSize = minBlockSize;
    m_maxOrder = static_cast<std::uint32_t>(std::countr_zero(count));
    GMEM_ASSERT(m_maxOrder < kMaxOrderCount);

    auto* bytes = static_cast<std::byte*>(metadata);
    m_next = reinterpret_cast<std::uint32_t*>(bytes);
    m_prev = m_next + count;
    m_state = reinterpret_cast<std::uint8_t*>(m_prev + count);
    Reset();
}

BuddyAllocator::BuddyAllocator(BuddyAllocator&& other) noexcept
    : m_state(std::exchange(other.m_state, nullptr)),
      m_next(std::exchange(other.m_next, nullptr)),
      m_prev(std::exchange(other.m_prev, nullptr)),
      m_minBlockSize(std::exchange(other.m_minBlockSize, 0)),
      m_maxOrder(std::exchange(other.m_maxOrder, 0)),
      m_nonEmptyOrders(std::exchange(other.m_nonEmptyOrders, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0))
{
    std::copy(std::begin(other.m_heads), std::end(other.m_heads), std::begin(m_heads));
}

BuddyAllocator& BuddyAllocator::operator=(BuddyAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_state = std::exchange(other.m_state, nullptr);
        m_next = std::exchange(other.m_next, nullptr);
        m_prev = std::exchange(other.m_prev, nullptr);
        m_minBlockSize = std::exchange(other.m_minBlockSize, 0);
        m_maxOrder = std::exchange(other.m_maxOrder, 0);
        m_nonEmptyOrders = std::exchange(other.m_nonEmptyOrders, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        std::copy(std::begin(other.m_heads), std::end(other.m_heads), std::begin(m_heads));
    }
    return *this;
}

void BuddyAllocator::Reset() noexcept
{
    if (m_state == nullptr)
    {
        return;
    }
    const std::size_t count = std::size_t{1} << m_maxOrder;
    std::memset(m_state, kNotStart, count);
    std::fill(std::begin(m_heads), std::end(m_heads), kNil);
    m_nonEmptyOrders = 0;
    m_freeBytes = 0;
    PushFree(0, m_maxOrder); // 全体を1つの空きブロックにする
}

//------------------------------------------------------------------------------
// order ごとの空きリスト（サイドテーブルの中の、番号でつないだ双方向リスト）
//------------------------------------------------------------------------------

void BuddyAllocator::PushFree(std::uint32_t index, std::uint32_t order) noexcept
{
    m_state[index] = static_cast<std::uint8_t>(order + 1);
    m_prev[index] = kNil;
    m_next[index] = m_heads[order];
    if (m_heads[order] != kNil)
    {
        m_prev[m_heads[order]] = index;
    }
    m_heads[order] = index;
    m_nonEmptyOrders |= 1u << order;
    m_freeBytes += m_minBlockSize << order;
}

void BuddyAllocator::RemoveFree(std::uint32_t index, std::uint32_t order) noexcept
{
    if (m_prev[index] != kNil)
    {
        m_next[m_prev[index]] = m_next[index];
    }
    else
    {
        m_heads[order] = m_next[index];
    }
    if (m_next[index] != kNil)
    {
        m_prev[m_next[index]] = m_prev[index];
    }
    if (m_heads[order] == kNil)
    {
        m_nonEmptyOrders &= ~(1u << order);
    }
    m_state[index] = kNotStart;
    m_freeBytes -= m_minBlockSize << order;
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

std::uint64_t BuddyAllocator::AllocateOffset(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (m_state == nullptr || size == 0 || size > Capacity() || alignment > Capacity())
    {
        return kInvalidOffset;
    }

    // order k のブロックのオフセットは、ブロックの大きさ（minBlockSize × 2^k）の倍数になる。
    // そこで、アライメントもブロックの大きさに含めてしまえば、自然にそろう
    const std::uint32_t order = OrderFor(std::max(size, alignment));

    // order 以上で、空きリストが空でない最小の order をビットマップで探す
    const std::uint32_t candidates = m_nonEmptyOrders & (~0u << order);
    if (candidates == 0)
    {
        return kInvalidOffset;
    }
    std::uint32_t current = static_cast<std::uint32_t>(std::countr_zero(candidates));
    const std::uint32_t index = m_heads[current];
    RemoveFree(index, current);

    // 必要な大きさになるまで半分に分割し、後ろ半分（相方）を空きリストに戻す
    while (current > order)
    {
        --current;
        PushFree(index + (1u << current), current);
    }

    m_state[index] = static_cast<std::uint8_t>(kUsedFlag | order);
    return static_cast<std::uint64_t>(index) * m_minBlockSize;
}

void BuddyAllocator::DeallocateOffset(std::uint64_t offset) noexcept
{
    if (m_state == nullptr || offset >= Capacity() || offset % m_minBlockSize != 0)
    {
        GMEM_ASSERT(false, "このアロケータが確保したオフセットではありません");
        return;
    }

    auto index = static_cast<std::uint32_t>(offset / m_minBlockSize);
    if ((m_state[index] & kUsedFlag) == 0) [[unlikely]]
    {
        GMEM_ASSERT(false, "二重解放か、確保していないオフセットです");
        return;
    }
    std::uint32_t order = m_state[index] & ~kUsedFlag;
    m_state[index] = kNotStart;

    // 相方が「同じ order の空きブロック」である限り、結合して上の order へ進む
    while (order < m_maxOrder)
    {
        const std::uint32_t buddy = index ^ (1u << order);
        if (m_state[buddy] != order + 1)
        {
            break; // 相方は使用中か、さらに分割されている
        }
        RemoveFree(buddy, order);
        index = std::min(index, buddy); // 結合したブロックの先頭は、2つのうち小さいほう
        ++order;
    }
    PushFree(index, order);
}

std::size_t BuddyAllocator::BlockSizeOf(std::uint64_t offset) const noexcept
{
    if (m_state == nullptr || offset >= Capacity() || offset % m_minBlockSize != 0)
    {
        return 0;
    }
    const std::uint8_t state = m_state[offset / m_minBlockSize];
    return (state & kUsedFlag) != 0 ? m_minBlockSize << (state & ~kUsedFlag) : 0;
}

std::size_t BuddyAllocator::FreeBlockCount(std::uint32_t order) const noexcept
{
    std::size_t count = 0;
    for (std::uint32_t index = m_heads[order]; index != kNil; index = m_next[index])
    {
        ++count;
    }
    return count;
}

bool BuddyAllocator::Validate() const noexcept
{
    if (m_state == nullptr)
    {
        return true;
    }

    // 1. 先頭から順に、ブロックの並びをたどる
    const std::size_t count = std::size_t{1} << m_maxOrder;
    std::size_t freeBytes = 0;
    std::size_t freeBlocks = 0;
    for (std::size_t index = 0; index < count;)
    {
        const std::uint8_t state = m_state[index];
        std::uint32_t order = 0;
        if ((state & kUsedFlag) != 0)
        {
            order = state & ~kUsedFlag;
        }
        else if (state != kNotStart)
        {
            order = state - 1u;
            freeBytes += m_minBlockSize << order;
            ++freeBlocks;
            // 結合し忘れ：相方も同じ order の空きなら、本来は1つになっているはず
            const std::size_t buddy = index ^ (std::size_t{1} << order);
            if (order < m_maxOrder && m_state[buddy] == state)
            {
                return false;
            }
        }
        else
        {
            return false; // ブロックの先頭のはずの場所が、先頭になっていない
        }
        if (order > m_maxOrder || index % (std::size_t{1} << order) != 0)
        {
            return false; // ブロックの位置が、大きさの倍数になっていない
        }
        // ブロックの内側は「先頭ではない」になっている
        for (std::size_t inner = index + 1; inner < index + (std::size_t{1} << order); ++inner)
        {
            if (m_state[inner] != kNotStart)
            {
                return false;
            }
        }
        index += std::size_t{1} << order;
    }

    // 2. 空きリストとビットマップが、ブロックの並びと一致するか確かめる
    std::size_t listed = 0;
    for (std::uint32_t order = 0; order <= m_maxOrder; ++order)
    {
        const bool bit = (m_nonEmptyOrders >> order) & 1;
        if (bit != (m_heads[order] != kNil))
        {
            return false;
        }
        std::uint32_t previous = kNil;
        for (std::uint32_t index = m_heads[order]; index != kNil; index = m_next[index])
        {
            if (m_prev[index] != previous || m_state[index] != order + 1)
            {
                return false;
            }
            previous = index;
            ++listed;
        }
    }
    return listed == freeBlocks && freeBytes == m_freeBytes;
}

} // namespace gmem
```


### 大きさの切り下げ

管理できる大きさは「最小ブロック × 2 のべき乗」に限られます。コンストラクタでは、渡された大きさを、この形の値に切り下げます（`std::bit_floor`）。1000 バイトを 64 バイトの最小ブロックで管理しようとすると、15 個の最小ブロックのうち 8 個、512 バイトしか使えません。バディアロケータを使うときは、管理する大きさを 2 のべき乗にしておくのが基本です。

### `AllocateOffset`

1. 要求の大きさ（とアライメントの大きいほう）を入れられる order を求める（`OrderFor`）
2. order 以上で、空きリストが空でない最小の order を探す
3. その order の空きリストの先頭のブロックを取り出す
4. 必要な order になるまで、半分に分割して後半を空きリストに戻す

2 の探索には、[第13章](chapter13.md)の TLSF と同じく、空でない order をビットマップで記録して `std::countr_zero` 1回で求めています。order の数は最大 32 なので、ループで探しても大差はありませんが、ビットマップのほうが分岐が少なく、時間も一定です。

**アライメントはブロックの大きさで満たします。** 大きさ 2^k のブロックのオフセットは必ず 2^k の倍数なので、要求のアライメントがブロックの大きさ以下なら、自然にそろいます。アライメントのほうが大きければ、アライメントの大きさのブロックを使います。TLSF のような転送用のヘッダは要りません。

### `DeallocateOffset`

1. 状態が「使用中のブロックの先頭」であることを確かめ、order を読み出す。違えば二重解放なので何もしない
2. バディ（`index ^ (1 << order)`）の状態が「同じ order の空きブロックの先頭」なら、バディを空きリストから取り除いて結合し、order を1つ上げて繰り返す
3. 結合が止まったら、ブロックを空きリストに入れる

結合したブロックの先頭は、2つのうち番号の小さいほう（`std::min(index, buddy)`）です。

### `Validate`

先頭から順にブロックをたどり、すべてのブロックが大きさの倍数の位置にあること、ブロックの内側の状態が「先頭ではない」になっていること、**同じ order の空きブロックどうしのバディが残っていないこと**（結合し忘れ）を確かめます。さらに、空きリストとビットマップが、たどった結果と一致することを確かめます。

## 14.4 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -34,12 +34,13 @@
     <Import Project="..\Build\Common.props" />
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
+    <ClInclude Include="include\gmem\BuddyAllocator.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
@@ -57,12 +58,13 @@
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="src\BoundaryTagBlock.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
+    <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -39,12 +39,13 @@
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
+    <ClCompile Include="BuddyAllocatorTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
```


### テストコード

**`Tests/BuddyAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::BuddyAllocator;

static_assert(gmem::Allocator<gmem::BuddyHeap>);
static_assert(gmem::OwningAllocator<gmem::BuddyHeap>);
static_assert(gmem::ResettableAllocator<gmem::BuddyHeap>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

struct BuddyEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096; // 領域の先頭はページ境界なので 4096 までそろう
    static constexpr std::size_t kCapacity = 1_MiB;
    static constexpr std::size_t kMinBlock = 64;

    BuddyEnv() : metadata(BuddyAllocator::MetadataSize(kCapacity, kMinBlock))
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Buddy", .size = kCapacity});
        heap = gmem::BuddyHeap(region->Base(), region->Size(), kMinBlock, metadata.data(), metadata.size());
    }

    ~BuddyEnv()
    {
        EXPECT_TRUE(heap.Buddy().Validate());
    }

    gmem::BuddyHeap& Get()
    {
        return heap;
    }

    std::vector<std::byte> metadata;
    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::BuddyHeap heap;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Buddy, AllocatorConformanceTest, ::testing::Types<BuddyEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// BuddyAllocator（オフセットだけを管理する）
//------------------------------------------------------------------------------

namespace {

// 1KB を 64 バイト単位で管理する（order 0 〜 4）
class BuddyAllocatorTest : public ::testing::Test
{
protected:
    BuddyAllocatorTest() : m_metadata(BuddyAllocator::MetadataSize(1024, 64)), m_buddy(1024, 64, m_metadata.data(), m_metadata.size())
    {
    }

    std::vector<std::byte> m_metadata;
    BuddyAllocator m_buddy;
};

} // namespace

TEST_F(BuddyAllocatorTest, Geometry)
{
    EXPECT_EQ(m_buddy.Capacity(), 1024u);
    EXPECT_EQ(m_buddy.FreeBytes(), 1024u);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u);
    EXPECT_EQ(BuddyAllocator::MetadataSize(1024, 64), 16u * 9u); // 最小ブロック 16 個 × 9 バイト

    EXPECT_EQ(m_buddy.OrderFor(1), 0u);
    EXPECT_EQ(m_buddy.OrderFor(64), 0u);
    EXPECT_EQ(m_buddy.OrderFor(65), 1u);  // 128 バイト
    EXPECT_EQ(m_buddy.OrderFor(200), 2u); // 256 バイト
}

TEST_F(BuddyAllocatorTest, SplitCreatesOneFreeBlockPerOrder)
{
    // 最小のブロックを確保すると、1024 → 512 + 512 → 256 + 256 → ... と分割される
    EXPECT_EQ(m_buddy.AllocateOffset(10), 0u);
    for (std::uint32_t order = 0; order < 4; ++order)
    {
        EXPECT_EQ(m_buddy.FreeBlockCount(order), 1u) << order;
    }
    EXPECT_EQ(m_buddy.FreeBlockCount(4), 0u);
    EXPECT_EQ(m_buddy.FreeBytes(), 1024u - 64u);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST_F(BuddyAllocatorTest, FreeMergesBackIntoOneBlock)
{
    const auto a = m_buddy.AllocateOffset(64);
    const auto b = m_buddy.AllocateOffset(64);
    EXPECT_EQ(b, 64u); // a の相方
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 512u); // 相方 b が使用中なので、まだ結合できない
    m_buddy.DeallocateOffset(b);

    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u); // 全部結合されて元に戻る
    EXPECT_EQ(m_buddy.FreeBlockCount(4), 1u);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST_F(BuddyAllocatorTest, NeighborsThatAreNotBuddiesDoNotMerge)
{
    // [0,64) [64,128) [128,256) を確保し、[64,128) と [128,256) を解放する。
    // 2つは隣り合っているが、相方どうしではない（64 の相方は 0、128 の相方は 256）ので結合しない
    const auto a = m_buddy.AllocateOffset(64);
    const auto b = m_buddy.AllocateOffset(64);
    const auto c = m_buddy.AllocateOffset(128);
    ASSERT_EQ(c, 128u);
    m_buddy.DeallocateOffset(b);
    m_buddy.DeallocateOffset(c);

    EXPECT_EQ(m_buddy.FreeBlockCount(0), 1u); // [64,128)：相方 [0,64) の a が使用中
    EXPECT_EQ(m_buddy.FreeBlockCount(1), 1u); // [128,256)：相方 [0,128) の中の a が使用中
    EXPECT_TRUE(m_buddy.Validate());
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(m_buddy.LargestFreeBlock(), 1024u);
}

TEST_F(BuddyAllocatorTest, OffsetsAreAlignedToBlockSize)
{
    const auto small = m_buddy.AllocateOffset(64);
    const auto big = m_buddy.AllocateOffset(256);
    EXPECT_EQ(small % 64, 0u);
    EXPECT_EQ(big % 256, 0u); // ブロックは自分の大きさの倍数の位置に置かれる
    EXPECT_EQ(m_buddy.AllocateOffset(10, 512), 512u); // アライメントもブロックの大きさで満たす
}

TEST_F(BuddyAllocatorTest, InternalFragmentation)
{
    const auto offset = m_buddy.AllocateOffset(65);
    EXPECT_EQ(m_buddy.BlockSizeOf(offset), 128u); // 65 バイトでも 128 バイトのブロックになる
}

TEST_F(BuddyAllocatorTest, ExhaustionReturnsInvalidOffset)
{
    for (int i = 0; i < 16; ++i)
    {
        ASSERT_NE(m_buddy.AllocateOffset(64), BuddyAllocator::kInvalidOffset);
    }
    EXPECT_EQ(m_buddy.AllocateOffset(1), BuddyAllocator::kInvalidOffset);
    EXPECT_EQ(m_buddy.AllocateOffset(2048), BuddyAllocator::kInvalidOffset);
}

TEST_F(BuddyAllocatorTest, DoubleFreeIsDetected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    const auto a = m_buddy.AllocateOffset(64);
    m_buddy.DeallocateOffset(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_buddy.DeallocateOffset(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_buddy.Validate());
}

TEST(BuddyAllocatorGeometryTest, CapacityIsRoundedDownToPowerOfTwoBlocks)
{
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(1000, 64));
    BuddyAllocator buddy(1000, 64, metadata.data(), metadata.size());
    EXPECT_EQ(buddy.Capacity(), 512u); // 1000 / 64 = 15 個 → 8 個（512 バイト）に切り下げる
}

TEST(BuddyAllocatorStressTest, RandomStress)
{
    constexpr std::size_t kCapacity = 4_MiB;
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(kCapacity, 64));
    BuddyAllocator buddy(kCapacity, 64, metadata.data(), metadata.size());

    std::vector<std::uint64_t> live;
    std::mt19937 rng(77);
    for (int step = 0; step < 30'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = 1 + rng() % 20'000;
            const auto offset = buddy.AllocateOffset(size);
            if (offset != BuddyAllocator::kInvalidOffset)
            {
                ASSERT_GE(buddy.BlockSizeOf(offset), size);
                ASSERT_EQ(offset % buddy.BlockSizeOf(offset), 0u);
                live.push_back(offset);
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            buddy.DeallocateOffset(live[index]);
            live[index] = live.back();
            live.pop_back();
        }
        if (step % 1000 == 0)
        {
            ASSERT_TRUE(buddy.Validate()) << step;
        }
    }
    for (const auto offset : live)
    {
        buddy.DeallocateOffset(offset);
    }
    EXPECT_EQ(buddy.LargestFreeBlock(), kCapacity);
    EXPECT_TRUE(buddy.Validate());
}

//------------------------------------------------------------------------------
// ゲームでの使い方：GPU のメモリのように、CPU から触れない資源を管理する
//------------------------------------------------------------------------------

TEST(BuddyAllocatorUsageTest, ManagesMemoryItNeverTouches)
{
    // 1GB の「ビデオメモリ」のオフセットを管理する。サイドテーブルは約 144KB（最小ブロック 64KB × 16384 個 × 9 バイト）
    constexpr std::size_t kVideoMemory = 1_GiB;
    constexpr std::size_t kMinBlock = 64_KiB; // GPU のメモリのページの大きさを想定
    std::vector<std::byte> metadata(BuddyAllocator::MetadataSize(kVideoMemory, kMinBlock));
    BuddyAllocator vram(kVideoMemory, kMinBlock, metadata.data(), metadata.size());

    const auto texture4k = vram.AllocateOffset(4096 * 4096 * 4); // 64MB
    const auto texture1k = vram.AllocateOffset(1024 * 1024 * 4); // 4MB
    const auto vertexBuffer = vram.AllocateOffset(300_KiB);      // 512KB のブロックになる
    ASSERT_NE(texture4k, BuddyAllocator::kInvalidOffset);
    ASSERT_NE(texture1k, BuddyAllocator::kInvalidOffset);
    ASSERT_NE(vertexBuffer, BuddyAllocator::kInvalidOffset);

    // オフセットは、そのまま GPU のヒープの中の位置として使える（大きさの倍数にそろっている）
    EXPECT_EQ(texture4k % (64_MiB), 0u);
    EXPECT_EQ(vram.BlockSizeOf(vertexBuffer), 512_KiB);

    vram.DeallocateOffset(texture1k);
    vram.DeallocateOffset(texture4k);
    vram.DeallocateOffset(vertexBuffer);
    EXPECT_EQ(vram.LargestFreeBlock(), kVideoMemory);
}
```


`BuddyAllocatorTest` は、1KB を 64 バイト単位（order 0〜4）で管理する小さなバディアロケータで、分割と結合の動きを1つずつ確かめます。

| テスト | 確かめること |
|---|---|
| `SplitCreatesOneFreeBlockPerOrder` | 最小のブロックを確保すると、order 0〜3 に空きブロックが1つずつできる（14.1節の図） |
| `FreeMergesBackIntoOneBlock` | バディが使用中の間は結合されず、両方を解放すると全体が1つに戻る |
| `NeighborsThatAreNotBuddiesDoNotMerge` | 隣り合っていてもバディでなければ結合しない |
| `OffsetsAreAlignedToBlockSize` | ブロックのオフセットはブロックの大きさの倍数。アライメントもブロックの大きさで満たす |
| `InternalFragmentation` | 65 バイトの要求でも 128 バイトのブロックになる |
| `CapacityIsRoundedDownToPowerOfTwoBlocks` | 1000 バイトは 512 バイトに切り下げられる |

`ManagesMemoryItNeverTouches` は、1GB の「ビデオメモリ」を、64KB の最小ブロックで管理する例です。`BuddyAllocator` はオフセットしか扱わないので、実際に 1GB のメモリを用意しなくてもテストできます。このテストが動くこと自体が、「管理するメモリに一切触れない」ことの証明になっています。

## 14.5 ベンチマーク

**`Benchmarks/BuddyAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct BuddyEnv
{
    static constexpr std::size_t kCapacity = 64_MiB;
    static constexpr std::size_t kMinBlock = 64;

    BuddyEnv() : metadata(gmem::BuddyAllocator::MetadataSize(kCapacity, kMinBlock))
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Buddy", .size = kCapacity, .prefault = true});
        heap = gmem::BuddyHeap(region->Base(), region->Size(), kMinBlock, metadata.data(), metadata.size());
    }

    gmem::BuddyHeap& Get()
    {
        return heap;
    }

    std::vector<std::byte> metadata;
    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::BuddyHeap heap;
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

//------------------------------------------------------------------------------
// テクスチャのストリーミング：2 のべき乗の大きさ（64KB 〜 4MB）のブロックを確保・解放し続ける。
// バディアロケータが得意なパターン。内部断片化がほとんど起きない
//------------------------------------------------------------------------------

constexpr int kStreamingOps = 4096;

const std::vector<std::uint32_t>& GetTextureSizes()
{
    static const std::vector<std::uint32_t> sizes = [] {
        std::vector<std::uint32_t> result;
        std::mt19937 rng(21);
        for (int i = 0; i < kStreamingOps; ++i)
        {
            result.push_back((64u * 1024u) << (rng() % 7)); // 64KB, 128KB, ..., 4MB
        }
        return result;
    }();
    return sizes;
}

template <class Env>
void BM_TextureStreaming(benchmark::State& state)
{
    const auto& sizes = GetTextureSizes();
    Env env;
    auto& allocator = env.Get();
    std::vector<void*> resident(16, nullptr); // 常に 16 枚のテクスチャが入れ替わりながら載っている
    std::mt19937 rng(5);
    std::size_t failures = 0;

    for (auto _ : state)
    {
        for (int i = 0; i < kStreamingOps; ++i)
        {
            void*& slot = resident[rng() % resident.size()];
            allocator.Deallocate(slot);
            slot = allocator.Allocate(sizes[i], 256);
            failures += slot == nullptr ? 1 : 0;
        }
    }
    for (void*& slot : resident)
    {
        allocator.Deallocate(slot);
    }
    state.SetItemsProcessed(state.iterations() * kStreamingOps);
    state.counters["failures"] = static_cast<double>(failures);
}

// 内部断片化の大きさ：ゲームらしい大きさの分布で、要求の合計に対するブロックの合計
void BM_BuddyInternalFragmentation(benchmark::State& state)
{
    BuddyEnv env;
    gmem::BuddyAllocator& buddy = env.heap.Buddy();
    std::mt19937 rng(8);
    std::size_t requested = 0;
    std::size_t reserved = 0;
    for (auto _ : state)
    {
        const std::size_t size = gmem::bench::SampleGameLikeSize(rng);
        const auto offset = buddy.AllocateOffset(size);
        requested += size;
        reserved += buddy.BlockSizeOf(offset);
        buddy.DeallocateOffset(offset);
    }
    state.counters["waste%"] = 100.0 * static_cast<double>(reserved - requested) / static_cast<double>(reserved);
}

} // namespace

using gmem::bench::BM_TraceLatency;

GMEM_ALLOCATOR_BENCHMARKS(BuddyEnv);
BENCHMARK_TEMPLATE(BM_TraceLatency, BuddyEnv)->Unit(benchmark::kMillisecond)->Iterations(20);

BENCHMARK_TEMPLATE(BM_TextureStreaming, TlsfCompareEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_TextureStreaming, BuddyEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_BuddyInternalFragmentation);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -39,12 +39,13 @@
       <!-- Google Benchmark が使う Windows のライブラリ -->
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
+    <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
```


`BuddyHeap` は共通ベンチマークのマクロにそのまま載せられます。加えて、バディアロケータが得意な**テクスチャのストリーミング**（64KB〜4MB の 2 のべき乗の大きさのブロックを、16 枚分入れ替え続ける）を TLSF と比べ、ゲームらしい大きさの分布での**内部断片化**の割合を測ります。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="(AllocDealloc<(BuddyEnv|TlsfEnv)>/64|Batch_.*<(BuddyEnv|TlsfEnv)>|GameLikeTrace<(BuddyEnv|TlsfEnv)>|TextureStreaming|InternalFrag|TraceLatency<(BuddyEnv|TlsfEnv)>)" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| ベンチマーク | TLSF | バディ |
|---|---|---|
| `BM_AllocDealloc/64` | 13.0 ns | **210 ns** |
| `BM_Batch_LIFO/1000` | 13.1 µs | 11.7 µs |
| `BM_Batch_FIFO/1000` | 12.9 µs | 11.7 µs |
| `BM_GameLikeTrace` | 1,600 µs | 1,074 µs |
| `BM_TextureStreaming`（4096 回の入れ替え） | 192 µs | 151 µs |
| `BM_TraceLatency` p99 / p99.9 | 47 ns / 74 ns | 36 ns / 57 ns |

内部断片化は、ゲームらしい大きさの分布で **25.5%** でした（`BM_BuddyInternalFragmentation`）。確保したブロックの約 4 分の 1 が、使われない詰め物です。

### 結果の読み方

**空のヒープでの小さな確保と解放は遅い。** `BM_AllocDealloc/64` は 210ns もかかりました。64MB の空のヒープから 64 バイトを確保すると、64MB → 32MB → … → 64 バイトと **20 回の分割**が起き、解放すると 20 回の結合で元に戻ります。毎回これを繰り返すので遅いのです。O(log n) の「log n」が、ここでは 20 回の空きリストの操作として現れています。ヒープがある程度使われていて、小さな空きブロックが残っていれば、分割は1〜2回で済みます（`BM_Batch_*` では、最初の1回以外は分割が少ないので速い）。

**ゲームらしいトレースでは最も速い。** TLSF の約 1.5 倍の速さでした。バディアロケータの処理は、空きリストの出し入れとビット演算だけで、ブロックの中身（ヘッダやフッタ）を読み書きしません。サイドテーブルは小さくまとまっているのでキャッシュに載りやすく、TLSF のようにブロックの前後のメモリに触る必要がありません。時間の分布の裾（p99.9）も 57ns と短く、TLSF と同等以上に安定しています。

**代わりにメモリを多く使う。** 25% の内部断片化は、汎用のヒープとしては大きすぎます。100MB のデータを置くのに、約 134MB の領域が必要になる計算です。

**2 のべき乗の大きさなら無駄がない。** テクスチャのストリーミングのように、もともと大きさが 2 のべき乗なら、内部断片化はゼロです。この場合、バディアロケータは TLSF より約 1.3 倍速く、しかもブロックが大きさの倍数の位置にそろうという利点もあります。

## 14.6 使いどころ

| 場面 | 理由 |
|---|---|
| **GPU のメモリ**（テクスチャ、バッファの配置） | 管理するメモリに触れずに済む。ブロックが大きさの倍数にそろう（GPU のリソースのアライメント要件を満たしやすい） |
| **ストリーミングのバッファ** | 大きさが 2 のべき乗のことが多く、内部断片化がない |
| **仮想メモリのページの管理** | ページの大きさが 2 のべき乗。大きなページ（2MB）と小さなページ（4KB）を混ぜて扱える |
| **ファイルの中の領域の管理** | オフセットだけで管理できる |
| [第15章](chapter15.md)のサイズクラスアロケータの**ページの供給元** | 決まった大きさのページを、そろった位置で切り出せる |

小さなオブジェクトや、大きさが 2 のべき乗から外れたデータには向きません。それらは TLSF や、次章のサイズクラスアロケータを使います。

## まとめ

- バディアロケータは、メモリを 2 のべき乗の大きさのブロックに分割し、解放したらバディと結合する。バディの位置は `index ^ (1 << order)` で求まる
- ブロックは自分の大きさの倍数の位置に置かれるので、大きなアライメントが自然に満たされる
- 管理情報をサイドテーブルに置き、オフセットだけを扱うことで、GPU のメモリのように CPU から触れない資源も管理できるようにした
- 空のヒープでの小さな確保は分割と結合が多く遅いが、ゲームらしいトレースでは本書の汎用アロケータの中で最も速く、時間の分布の裾も短かった
- 内部断片化はゲームらしい大きさの分布で約 25%。大きさが 2 のべき乗のデータに向いている
