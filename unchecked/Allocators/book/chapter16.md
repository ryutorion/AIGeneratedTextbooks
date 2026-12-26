# 第16章 再配置可能ヒープとデフラグメンテーション

[← 前章：サイズクラス（スラブ）アロケータ](chapter15.md) ｜ [目次へ戻る](README.md) ｜ [次章：並行処理の基礎 →](chapter17.md)

ここまでのアロケータは、断片化を**防ぐ**工夫（寿命で分ける、大きさをそろえる、結合する、Good-Fit で選ぶ）をしてきました。しかし、大きさも寿命もばらばらなデータを何時間も扱い続ければ、断片化は少しずつ進みます。空きの合計は十分なのに、大きなブロックが確保できない――。家庭用ゲーム機の長時間プレイで起きる、最も厄介なメモリの問題です。

断片化を**解消する**方法は、本質的に1つしかありません。使用中のブロックを**移動**して、空きを1か所に集めることです。これを**デフラグメンテーション**（デフラグ）や**コンパクション**と呼びます。

問題は、ブロックを移動すると、そのブロックを指しているポインタがすべて無効になることです。本章では、ポインタの代わりに**ハンドル**でブロックを参照する**再配置可能ヒープ**を作り、ブロックを自由に移動できるようにします。さらに、デフラグをフレームごとに少しずつ進めて、ゲームを止めずに断片化を解消する方法を考えます。

## 16.1 ハンドル経由のアクセスと間接参照

### ポインタを持たせない

ブロックを移動できるようにするには、利用者に**ブロックのアドレスを直接持たせない**ことが必要です。代わりに、[第11章](chapter11.md)の `HandlePool` と同じ、番号と世代からなるハンドルを渡します。

```text
利用者が持つもの: ハンドル {index=7, generation=3}
                     │
                     ▼
ハンドルの表:   [0][1]...[7: offset=4096, generation=3]...
                                │
                                ▼
ヒープ:         [....][ヘッダ|ブロックの中身 ...][....]
```

ブロックを使うときは、`heap.Get(handle)` でハンドルの表を引いてポインタを得ます。ブロックを移動したら、ハンドルの表の `offset` を書き換えるだけで、利用者が持っているハンドルはそのまま使い続けられます。

これは、古いゲーム機や Mac OS の「ハンドル」（ポインタへのポインタ）と同じ考え方です。メモリが極端に少なかった時代、移動できるメモリブロックで断片化を防ぐのは標準的な手法でした。

### `Get` で得たポインタの寿命

`Get` で得たポインタは、**次にデフラグを行うまで**しか使えません。ゲームのコードでは、「フレームの最初にデフラグを少し進め、その後のフレームの処理の中ではポインタを自由に使う」という使い方が基本になります。

長い時間ポインタを使い続けたいとき（GPU へのアップロード中、別スレッドの読み込み中など）は、**Pin** でブロックを固定します。Pin している間、そのブロックはデフラグで移動しません。

## 16.2 コンパクション（詰め直し）の実装

### ヒープの構造

再配置可能ヒープは、[第7章](chapter07.md)のリニアアロケータとほぼ同じ構造です。

- **確保**：ヒープの末尾から切り出す。O(1)
- **解放**：ブロックのヘッダに「死んだ」印を付けるだけ。O(1)。メモリはまだ戻らない
- **デフラグ**：生きているブロックを前に詰め、末尾を巻き戻す

空きブロックのリストも、結合も、探索もありません。断片化は、デフラグで定期的に解消すればよいからです。確保と解放はリニアアロケータ並みに速く、空きの管理はデフラグという別の処理に任せる、という役割分担です。

各ブロックの先頭には 16 バイトのヘッダを置き、ブロックの大きさと、そのブロックを指す**ハンドルの番号**を記録します。デフラグでブロックを移動したとき、このハンドルの番号からハンドルの表の項目を見つけて、位置を書き換えます。

### コンパクションのアルゴリズム

コンパクションは、2つのカーソルを使って、ヒープを先頭から1回たどるだけで済みます。

- `m_scan`：次に調べるブロック
- `m_compact`：次に生きているブロックを置く位置

```text
開始:   [生A][死 ][生B][死 ][死 ][生C]
         ↑scan, compact

        生A は移動不要（scan == compact）→ 両方進める
        死 は飛ばす（scan だけ進める）
        生B を compact の位置へ移動 → ハンドルの位置を書き換え
        ...

終了:   [生A][生B][生C]
                        ↑ここが新しい末尾
```

ブロックの移動先は常に移動元より前（または同じ）なので、`std::memmove` で前に詰めていけば、まだ調べていないブロックを壊すことはありません。範囲が重なりうるので、`memcpy` ではなく `memmove` を使います。

## 16.3 デフラグを複数フレームに分散させる

### 少しずつ詰める

ヒープ全体を一度に詰めると、数 MB のメモリを移動するので、数百マイクロ秒から数ミリ秒かかります。フレームの途中でこれが起きると、カクつきになります。

そこで、`Defragment(maxBytesToMove)` で、1回に移動するバイト数の上限（予算）を指定できるようにしました。上限に達したら、2つのカーソルの位置を覚えたまま処理を止め、次の呼び出しで続きから進めます。

途中で止めたとき、ヒープは次の3つの範囲に分かれています。

```text
[ 詰め終わった生きているブロック ][ ゴミ ][ まだ調べていないブロック ][ 新しく確保したブロック ]
0                          m_compact   m_scan                            m_used
```

ゴミの範囲には、全体を1つの「死んだブロック」のヘッダを書いておきます。こうしておけば、デフラグの途中でも、ヒープを先頭から最後までたどれます（`Validate` で確かめられる）。

デフラグの途中でも、確保と解放は普通に行えます。新しいブロックは末尾（`m_used`）に確保され、デフラグがそこまで進めば一緒に詰められます。

### Pin されたブロック

Pin されたブロックに出会ったら、動かさずに飛び越えます。ただし、その手前の隙間（`m_compact` から Pin されたブロックまで）は詰められないので、死んだブロックとして残し、Pin されたブロックの後ろから詰め直します。Pin を長く続けると断片化が残るので、Pin は短く使うのが原則です。

## 16.4 実装

**`Allocators/include/gmem/RelocatableHeap.h`**（新規）

```cpp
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
```


**`Allocators/src/RelocatableHeap.cpp`**（新規）

```cpp
#include "gmem/RelocatableHeap.h"

#include "gmem/MemoryArena.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// ハンドルの表とブロックの構造
//
//   ハンドルの表：[Entry][Entry]...   ハンドルの index 番目が、ブロックの位置（offset）を持つ
//   ヒープ：      [Header|ペイロード][Header|ペイロード]...
//
//   ブロックのヘッダには、そのブロックを指すハンドルの番号を書く（死んだブロックは kDead）。
//   デフラグでブロックを動かしたら、ヘッダの番号から Entry を見つけて offset を書き換える。
//   利用者はハンドルを持っているだけなので、ブロックが動いても気づかない。
//------------------------------------------------------------------------------

namespace {

constexpr std::uint32_t kDead = 0xFFFF'FFFF;        // 死んだブロック（またはピンの手前の隙間）
constexpr std::uint32_t kEndOfList = 0xFFFF'FFFF;   // 空いているハンドルのリストの終わり
constexpr std::uint32_t kAliveEntry = 0xFFFF'FFFE;  // 使用中のハンドルの印

} // namespace

struct RelocatableHeap::Entry
{
    std::size_t offset;      // ブロックの先頭（ヘッダ）の位置
    std::uint32_t generation;
    std::uint32_t nextFree;  // 空いていれば次の空きハンドル、使用中なら kAliveEntry
    std::uint32_t pinCount;
};

struct RelocatableHeap::BlockHeader
{
    std::uint32_t size;        // ブロック全体の大きさ（ヘッダを含む、16 の倍数）
    std::uint32_t handleIndex; // このブロックを指すハンドル。死んでいれば kDead
    std::uint64_t padding;
};
RelocatableHeap::RelocatableHeap(void* buffer, std::size_t size, std::uint32_t maxHandles) noexcept
{
    static_assert(sizeof(BlockHeader) == kHeaderSize);
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    auto* begin = AlignUp(static_cast<std::byte*>(buffer), alignof(Entry));
    const std::size_t tableBytes = AlignUp(sizeof(Entry) * maxHandles, kAlignment);
    auto* heap = AlignUp(begin + tableBytes, kAlignment);
    const auto overhead = static_cast<std::size_t>(heap - static_cast<std::byte*>(buffer));
    if (maxHandles == 0 || size <= overhead)
    {
        GMEM_ASSERT(false, "バッファが小さすぎます");
        return;
    }

    m_entries = reinterpret_cast<Entry*>(begin); // Entry は使うときに作る
    m_maxHandles = std::min(maxHandles, kAliveEntry - 1);
    m_freeHandle = kEndOfList;
    m_heap = heap;
    m_capacity = AlignDown(size - overhead, kAlignment);
}

RelocatableHeap::RelocatableHeap(ArenaRegion& region, std::uint32_t maxHandles) noexcept
    : RelocatableHeap(region.Base(), region.CommittedSize() == region.Size() ? region.Size() : 0, maxHandles)
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(), "RelocatableHeap には全体がコミット済みの領域（Upfront）を渡すこと");
}

RelocatableHeap::Entry* RelocatableHeap::EntryOf(HeapHandle handle) const noexcept
{
    if (handle.index >= m_untouchedHandles)
    {
        return nullptr;
    }
    Entry* entry = &m_entries[handle.index];
    if (entry->nextFree != kAliveEntry || entry->generation != handle.generation)
    {
        return nullptr;
    }
    return entry;
}

RelocatableHeap::BlockHeader* RelocatableHeap::HeaderAt(std::size_t offset) const noexcept
{
    return std::launder(reinterpret_cast<BlockHeader*>(m_heap + offset));
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

HeapHandle RelocatableHeap::Allocate(std::size_t size) noexcept
{
    if (m_heap == nullptr || size == 0 || size > m_capacity)
    {
        return {};
    }
    const std::size_t blockSize = AlignUp(kHeaderSize + size, kAlignment);
    if (blockSize > m_capacity - m_used || blockSize > UINT32_MAX)
    {
        return {}; // 末尾に空きがない
    }

    // ハンドルを用意する
    std::uint32_t index = 0;
    if (m_freeHandle != kEndOfList)
    {
        index = m_freeHandle;
        m_freeHandle = m_entries[index].nextFree;
    }
    else if (m_untouchedHandles < m_maxHandles)
    {
        index = m_untouchedHandles++;
        ::new (&m_entries[index]) Entry{0, 1, 0, 0};
    }
    else
    {
        return {}; // ハンドルが足りない
    }

    // ヒープの末尾から切り出す
    Entry& entry = m_entries[index];
    entry.offset = m_used;
    entry.nextFree = kAliveEntry;
    entry.pinCount = 0;
    ::new (m_heap + m_used) BlockHeader{static_cast<std::uint32_t>(blockSize), index, 0};
    DebugFill(m_heap + m_used + kHeaderSize, size, kAllocatedFill);

    m_used += blockSize;
    m_liveBytes += blockSize;
    ++m_liveCount;
    return {index, entry.generation};
}

bool RelocatableHeap::Free(HeapHandle handle) noexcept
{
    Entry* entry = EntryOf(handle);
    if (entry == nullptr)
    {
        return false;
    }
    GMEM_ASSERT(entry->pinCount == 0, "Pin したままのブロックを解放しようとしています");

    // ブロックには「死んだ」印を付けるだけ。メモリは次のデフラグで詰められる
    BlockHeader* header = HeaderAt(entry->offset);
    header->handleIndex = kDead;
    DebugFill(m_heap + entry->offset + kHeaderSize, header->size - kHeaderSize, kFreedFill);
    m_liveBytes -= header->size;
    --m_liveCount;

    // 末尾のブロックなら、すぐに末尾を戻せる（リニアアロケータの巻き戻しと同じ）
    if (!m_defragmenting && entry->offset + header->size == m_used)
    {
        m_used = entry->offset;
    }

    // ハンドルを空きに戻し、世代を進めて古いハンドルを無効にする
    if (++entry->generation == 0)
    {
        entry->generation = 1;
    }
    entry->nextFree = m_freeHandle;
    m_freeHandle = handle.index;
    return true;
}

void* RelocatableHeap::Get(HeapHandle handle) const noexcept
{
    const Entry* entry = EntryOf(handle);
    return entry != nullptr ? m_heap + entry->offset + kHeaderSize : nullptr;
}

std::size_t RelocatableHeap::SizeOf(HeapHandle handle) const noexcept
{
    const Entry* entry = EntryOf(handle);
    return entry != nullptr ? HeaderAt(entry->offset)->size - kHeaderSize : 0;
}

void RelocatableHeap::Pin(HeapHandle handle) noexcept
{
    if (Entry* entry = EntryOf(handle))
    {
        ++entry->pinCount;
    }
}

void RelocatableHeap::Unpin(HeapHandle handle) noexcept
{
    if (Entry* entry = EntryOf(handle))
    {
        GMEM_ASSERT(entry->pinCount > 0, "Pin していないブロックを Unpin しようとしています");
        --entry->pinCount;
    }
}

//------------------------------------------------------------------------------
// デフラグ（コンパクション）
//
//   [生][死][生][死][死][生]    m_scan で先頭から調べ、生きているブロックを m_compact の位置へ動かす
//   ↓
//   [生][生][生]                 m_used = m_compact に戻す
//
//   途中で止めても、[0, m_compact) は詰め終わった生きているブロック、[m_compact, m_scan) はゴミ、
//   [m_scan, m_used) はまだ調べていないブロック、という状態が保たれる。
//   ゴミの範囲には、ヒープをたどれるように「死んだブロック」のヘッダを1つ書いておく。
//------------------------------------------------------------------------------

std::size_t RelocatableHeap::Defragment(std::size_t maxBytesToMove) noexcept
{
    if (!m_defragmenting)
    {
        if (DeadBytes() == 0)
        {
            return 0; // 詰めるものがない
        }
        m_defragmenting = true;
        m_scan = 0;
        m_compact = 0;
    }

    std::size_t moved = 0;
    while (m_scan < m_used && moved < maxBytesToMove)
    {
        BlockHeader* header = HeaderAt(m_scan);
        const std::uint32_t size = header->size;

        if (header->handleIndex == kDead)
        {
            m_scan += size; // 死んだブロックは飛ばす
            continue;
        }

        Entry& entry = m_entries[header->handleIndex];
        if (entry.pinCount > 0)
        {
            // Pin されたブロックは動かせない。手前の隙間を死んだブロックとして残し、その後ろから詰め直す
            if (m_compact < m_scan)
            {
                ::new (m_heap + m_compact) BlockHeader{static_cast<std::uint32_t>(m_scan - m_compact), kDead, 0};
            }
            m_scan += size;
            m_compact = m_scan;
            continue;
        }

        if (m_compact != m_scan)
        {
            // 生きているブロックを前に動かし、ハンドルの表の位置を書き換える。範囲が重なりうるので memmove
            std::memmove(m_heap + m_compact, m_heap + m_scan, size);
            entry.offset = m_compact;
            moved += size;
        }
        m_compact += size;
        m_scan += size;
    }

    if (m_scan >= m_used)
    {
        // 最後まで調べ終わった。末尾を詰めた位置に戻す
        m_used = m_compact;
        m_defragmenting = false;
    }
    else if (m_compact < m_scan)
    {
        // 途中で止めた。ゴミの範囲を1つの死んだブロックにして、ヒープをたどれるようにしておく
        ::new (m_heap + m_compact) BlockHeader{static_cast<std::uint32_t>(m_scan - m_compact), kDead, 0};
    }
    return moved;
}

void RelocatableHeap::DefragmentAll() noexcept
{
    do
    {
        Defragment(SIZE_MAX);
    } while (m_defragmenting);
}

bool RelocatableHeap::Validate() const noexcept
{
    std::size_t liveBytes = 0;
    std::uint32_t liveCount = 0;
    for (std::size_t offset = 0; offset < m_used;)
    {
        const BlockHeader* header = HeaderAt(offset);
        if (header->size < kHeaderSize || header->size % kAlignment != 0 || header->size > m_used - offset)
        {
            return false;
        }
        if (header->handleIndex != kDead)
        {
            if (header->handleIndex >= m_untouchedHandles)
            {
                return false;
            }
            const Entry& entry = m_entries[header->handleIndex];
            if (entry.nextFree != kAliveEntry || entry.offset != offset)
            {
                return false; // ハンドルの表とブロックの位置が一致しない
            }
            liveBytes += header->size;
            ++liveCount;
        }
        offset += header->size;
    }
    return liveBytes == m_liveBytes && liveCount == m_liveCount;
}

} // namespace gmem
```


ハンドルの表は、バッファの先頭に置きます。最大のハンドルの数を作るときに決めるので、表の大きさも固定です。ハンドルの番号と世代の管理は、[第11章](chapter11.md)の `HandlePool` と同じです。

`Free` では、解放するブロックがヒープの末尾にあれば、すぐに末尾を巻き戻します（デフラグの途中を除く）。一時的に確保してすぐ解放するような使い方なら、デフラグを待たずにメモリが戻ります。

## 16.5 テスト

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
+    <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
@@ -66,12 +67,13 @@
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
+    <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\TlsfAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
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
+    <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
```


### テストコード

**`Tests/RelocatableHeapTests.cpp`**（新規）

```cpp
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::HeapHandle;
using gmem::RelocatableHeap;

namespace {

class RelocatableHeapTest : public ::testing::Test
{
protected:
    RelocatableHeapTest() : m_buffer(64_KiB), m_heap(m_buffer.data(), m_buffer.size(), 256) {}

    std::vector<std::byte> m_buffer;
    RelocatableHeap m_heap;
};

} // namespace

TEST_F(RelocatableHeapTest, AllocateGetFree)
{
    const HeapHandle a = m_heap.Allocate(100);
    ASSERT_FALSE(a.IsNull());
    void* p = m_heap.Get(a);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, RelocatableHeap::kAlignment));
    EXPECT_GE(m_heap.SizeOf(a), 100u);

    EXPECT_TRUE(m_heap.Free(a));
    EXPECT_EQ(m_heap.Get(a), nullptr); // 解放したハンドルは無効
    EXPECT_FALSE(m_heap.Free(a));      // 二重解放は検出できる
}

TEST_F(RelocatableHeapTest, FreeingTailRewindsImmediately)
{
    const HeapHandle a = m_heap.Allocate(100);
    const HeapHandle b = m_heap.Allocate(100);
    const auto usedAfterA = m_heap.UsedBytes() / 2;
    m_heap.Free(b);
    EXPECT_EQ(m_heap.UsedBytes(), usedAfterA); // 末尾のブロックはすぐに戻る
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    m_heap.Free(a);
    EXPECT_EQ(m_heap.UsedBytes(), 0u);
}

TEST_F(RelocatableHeapTest, DefragmentMovesBlocksAndKeepsContents)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 10; ++i)
    {
        handles.push_back(m_heap.Allocate(200));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 200, i);
    }
    // 偶数番目を解放して、穴だらけにする
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }
    const auto usedBefore = m_heap.UsedBytes();
    const void* before = m_heap.Get(handles[9]);
    EXPECT_GT(m_heap.DeadBytes(), 0u);

    m_heap.DefragmentAll();

    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    EXPECT_LT(m_heap.UsedBytes(), usedBefore);
    EXPECT_NE(m_heap.Get(handles[9]), before); // ブロックは動いた
    for (std::uint32_t i = 1; i < 10; i += 2)
    {
        // ハンドルはそのまま使え、中身も保たれている
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 200, i)) << i;
    }
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(RelocatableHeapTest, AllocationFailsUntilDefragmented)
{
    // ヒープを 1KB のブロックで埋めてから、1つおきに解放する
    std::vector<HeapHandle> handles;
    for (;;)
    {
        const HeapHandle h = m_heap.Allocate(1000);
        if (h.IsNull())
        {
            break;
        }
        handles.push_back(h);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }
    // 空きの合計は十分でも、末尾に空きがないので確保できない
    EXPECT_GT(m_heap.DeadBytes(), 10'000u);
    EXPECT_TRUE(m_heap.Allocate(10'000).IsNull());

    m_heap.DefragmentAll();
    EXPECT_FALSE(m_heap.Allocate(10'000).IsNull()); // 詰めたら確保できる
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(RelocatableHeapTest, IncrementalDefragmentWithBudget)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 40; ++i)
    {
        handles.push_back(m_heap.Allocate(500));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 500, i);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }

    // 1回に 2KB まで動かす。何回かに分けて終わる
    int calls = 0;
    do
    {
        const std::size_t moved = m_heap.Defragment(2_KiB);
        EXPECT_LE(moved, 2_KiB + 512); // 予算を超えるのは、最後の1ブロック分まで
        EXPECT_TRUE(m_heap.Validate()) << calls; // 途中でも構造は正しい
        ++calls;
    } while (m_heap.IsDefragmenting());

    EXPECT_GT(calls, 1);
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    for (std::uint32_t i = 1; i < 40; i += 2)
    {
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 500, i)) << i;
    }
}

TEST_F(RelocatableHeapTest, AllocateAndFreeDuringIncrementalDefragment)
{
    std::vector<HeapHandle> handles;
    for (std::uint32_t i = 0; i < 20; ++i)
    {
        handles.push_back(m_heap.Allocate(300));
        gmem::test::FillPattern(m_heap.Get(handles.back()), 300, i);
    }
    for (std::size_t i = 0; i < handles.size(); i += 2)
    {
        m_heap.Free(handles[i]);
    }

    m_heap.Defragment(1_KiB); // 途中まで
    ASSERT_TRUE(m_heap.IsDefragmenting());

    // デフラグの途中でも、確保と解放ができる
    const HeapHandle late = m_heap.Allocate(300);
    gmem::test::FillPattern(m_heap.Get(late), 300, 99);
    m_heap.Free(handles[1]); // 詰め終わった側のブロック
    m_heap.Free(handles[19]); // まだ調べていない側のブロック

    m_heap.DefragmentAll();
    EXPECT_TRUE(m_heap.Validate());
    EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(late), 300, 99));
    for (std::uint32_t i = 3; i < 19; i += 2)
    {
        EXPECT_TRUE(gmem::test::CheckPattern(m_heap.Get(handles[i]), 300, i)) << i;
    }
}

TEST_F(RelocatableHeapTest, PinnedBlockDoesNotMove)
{
    const HeapHandle a = m_heap.Allocate(100);
    const HeapHandle pinned = m_heap.Allocate(100);
    const HeapHandle c = m_heap.Allocate(100);
    m_heap.Free(a);

    m_heap.Pin(pinned);
    void* before = m_heap.Get(pinned);
    m_heap.DefragmentAll();
    EXPECT_EQ(m_heap.Get(pinned), before); // Pin したブロックは動かない
    EXPECT_TRUE(m_heap.Validate());
    EXPECT_GT(m_heap.DeadBytes(), 0u); // 手前の隙間は残る

    m_heap.Unpin(pinned);
    m_heap.DefragmentAll();
    EXPECT_NE(m_heap.Get(pinned), before); // Unpin すれば次のデフラグで動く
    EXPECT_EQ(m_heap.DeadBytes(), 0u);
    (void)c;
}

TEST(RelocatableHeapStressTest, RandomOperationsWithFrequentDefragment)
{
    std::vector<std::byte> buffer(1_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), 4096);

    struct Live
    {
        HeapHandle handle;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(31);

    for (std::uint32_t step = 0; step < 30'000; ++step)
    {
        const auto roll = rng() % 100;
        if (live.empty() || roll < 50)
        {
            const std::size_t size = 1 + rng() % 3000;
            HeapHandle h = heap.Allocate(size);
            if (h.IsNull())
            {
                heap.DefragmentAll(); // 空きが足りなければ詰めてから、もう一度
                h = heap.Allocate(size);
            }
            if (!h.IsNull())
            {
                gmem::test::FillPattern(heap.Get(h), size, step);
                live.push_back({h, size, step});
            }
        }
        else if (roll < 95)
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(heap.Get(live[index].handle), live[index].size, live[index].seed));
            heap.Free(live[index].handle);
            live[index] = live.back();
            live.pop_back();
        }
        else
        {
            heap.Defragment(16_KiB); // ときどき少しずつ詰める
        }
        if (step % 1000 == 0)
        {
            ASSERT_TRUE(heap.Validate()) << step;
        }
    }
    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(heap.Get(block.handle), block.size, block.seed));
    }
}
```


再配置可能ヒープは `Allocator` concept を満たさない（ポインタではなくハンドルを返す）ので、共通テストは使えません。その代わり、デフラグの性質を確かめるテストを手厚く書いています。

| テスト | 確かめること |
|---|---|
| `DefragmentMovesBlocksAndKeepsContents` | ブロックが実際に移動し、ハンドルはそのまま使え、中身が保たれる |
| `AllocationFailsUntilDefragmented` | 空きの合計が十分でも末尾に空きがなければ確保できず、詰めれば確保できる |
| `IncrementalDefragmentWithBudget` | 予算を指定すると何回かに分けて終わり、途中でも構造が正しい |
| `AllocateAndFreeDuringIncrementalDefragment` | デフラグの途中で、詰め終わった側と、まだ調べていない側のブロックを解放しても壊れない |
| `PinnedBlockDoesNotMove` | Pin したブロックは動かず、Unpin すれば次のデフラグで動く |
| `RandomOperationsWithFrequentDefragment` | 3 万回のランダムな操作の中で、少しずつのデフラグと全部のデフラグを混ぜても、中身が壊れない |

`AllocateAndFreeDuringIncrementalDefragment` は、「途中で止めても状態が正しい」ことを確かめる大切なテストです。デフラグの途中の状態は、普通に使っていると一瞬しか存在しないので、意図して作らないとテストできません。

## 16.6 ベンチマーク

**`Benchmarks/RelocatableHeapBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::HeapHandle;
using gmem::RelocatableHeap;

namespace {

//------------------------------------------------------------------------------
// フレームのシミュレーション：毎フレーム、生きているブロックからランダムに 10 個を解放し、
// ランダムな大きさ（64 〜 8KB）のブロックを 10 個確保する（1フレームに約 40KB が入れ替わる）。
// ヒープは 12MB で、生きている量は 5MB 前後。フレームの最後に Defragment(予算) を呼ぶ。
// 予算 0 は「確保に失敗したときだけ、全部を詰める」。
// 1フレームの時間を記録し、平均と最大（全部を詰めたフレームの停止時間）を報告する。
//------------------------------------------------------------------------------

constexpr std::size_t kHeapSize = 12_MiB;
constexpr int kOpsPerFrame = 10;

void BM_RelocatableFrames(benchmark::State& state)
{
    const auto budget = static_cast<std::size_t>(state.range(0)) * 1_KiB;
    const double ticksPerNs = gmem::bench::TscTicksPerNanosecond();

    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 32_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Reloc", .size = kHeapSize, .prefault = true});
    RelocatableHeap heap(*region, 16 * 1024);

    std::mt19937 rng(17);
    std::uniform_int_distribution<std::size_t> sizeDist(64, 8 * 1024);
    std::vector<HeapHandle> live;
    while (heap.LiveBytes() < 5_MiB)
    {
        live.push_back(heap.Allocate(sizeDist(rng)));
    }

    std::size_t fullDefrags = 0;
    std::size_t movedBytes = 0;
    std::size_t frames = 0;
    std::uint64_t maxTicks = 0;
    for (auto _ : state)
    {
        const std::uint64_t begin = __rdtsc();
        for (int i = 0; i < kOpsPerFrame; ++i)
        {
            const std::size_t index = rng() % live.size();
            heap.Free(live[index]);
            HeapHandle h = heap.Allocate(sizeDist(rng));
            if (h.IsNull())
            {
                heap.DefragmentAll(); // 末尾に空きがない：全部を詰める（大きな停止）
                ++fullDefrags;
                h = heap.Allocate(sizeDist(rng));
            }
            live[index] = h;
        }
        if (budget > 0)
        {
            movedBytes += heap.Defragment(budget); // 少しずつ詰める
        }
        maxTicks = std::max(maxTicks, __rdtsc() - begin);
        ++frames;
    }
    state.counters["fullDefrags"] = static_cast<double>(fullDefrags);
    state.counters["movedKiB/frame"] = static_cast<double>(movedBytes) / 1024.0 / static_cast<double>(frames);
    state.counters["maxFrame_us"] = static_cast<double>(maxTicks) / ticksPerNs / 1000.0;
}
BENCHMARK(BM_RelocatableFrames)->ArgName("budgetKiB")->Arg(0)->Arg(64)->Arg(256)->Iterations(20000)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// ハンドルを使うコスト：1 万個のオブジェクトの値を合計する（ポインタで持つ場合と比べる）
//------------------------------------------------------------------------------

constexpr int kObjects = 10'000;

void BM_AccessThroughHandle(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), kObjects);
    std::vector<HeapHandle> handles;
    for (int i = 0; i < kObjects; ++i)
    {
        handles.push_back(heap.Allocate(64));
        *static_cast<int*>(heap.Get(handles.back())) = i;
    }
    for (auto _ : state)
    {
        std::int64_t sum = 0;
        for (const HeapHandle h : handles)
        {
            sum += *static_cast<const int*>(heap.Get(h));
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_AccessThroughHandle);

void BM_AccessThroughPointer(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    RelocatableHeap heap(buffer.data(), buffer.size(), kObjects);
    std::vector<const int*> pointers;
    for (int i = 0; i < kObjects; ++i)
    {
        const HeapHandle h = heap.Allocate(64);
        *static_cast<int*>(heap.Get(h)) = i;
        pointers.push_back(static_cast<const int*>(heap.Get(h)));
    }
    for (auto _ : state)
    {
        std::int64_t sum = 0;
        for (const int* p : pointers)
        {
            sum += *p;
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_AccessThroughPointer);

} // namespace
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
+    <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
     <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
```


`BM_RelocatableFrames` は、12MB のヒープに 5MB 前後のデータが生きている状態で、毎フレーム 10 個のブロック（約 40KB）を入れ替えるシミュレーションです。フレームの最後に、予算を指定して `Defragment` を呼びます。予算 0 は、少しずつのデフラグをせず、確保に失敗したときだけ全部を詰めます。フレームごとの時間を測り、平均と**最大**を報告します。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="RelocatableFrames|AccessThrough" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| 1フレームの予算 | 平均のフレーム時間 | 最大のフレーム時間 | 全部を詰めた回数（2 万フレーム） |
|---|---|---|---|
| 0（失敗したら全部） | 1.4 µs | 428 µs | 118 |
| 64KB | 2.8 µs | 368 µs | 165 |
| 256KB | 8.7 µs | 124 µs | **0** |

**少しずつ詰めると、停止がなくなる。** 予算 256KB では、2 万フレームの間に一度も全部を詰める必要がありませんでした。最大のフレーム時間は 124µs で、予算 0 の 428µs の 3 分の 1 以下です（この 124µs にも、OS の割り込みなどが含まれている可能性があります）。平均のコストは増えますが、毎フレーム一定で予測できます。ゲームにとっては、平均が少し増えても最大が小さいほうが望ましいのです。

**予算が足りないと、かえって悪くなる。** 予算 64KB では、全部を詰める回数が予算 0 より**増えました**。最初は意外でしたが、理由を考えると納得できます。

1回のデフラグの「周回」では、ヒープの先頭から最後まで生きているブロックをほぼすべて移動する必要があります（解放はランダムに起きるので、最初の穴はヒープの先頭近くにあることが多い）。生きている量 5MB を 64KB ずつ移動すると、1周に約 80 フレームかかります。その間にも、毎フレーム 40KB の新しいブロックが末尾に確保されるので、末尾の空きは約 3.2MB 減ります。1周で取り戻せるのは「周回の間に解放されたブロック」の分だけなので、空きはほとんど増えず、ときどき末尾が尽きて全部を詰めることになります。そのうえ、途中まで進めた周回は無駄になります。

おおまかに言えば、少しずつのデフラグが追いつくには、次の条件が必要です。

```text
ヒープの空き ＞ 2 × （1フレームに入れ替わる量）×（生きている量 ÷ 1フレームの予算）
```

予算 256KB なら、1周は約 20 フレーム、その間の入れ替わりは約 0.8MB で、空き（約 7MB）に十分収まります。予算は、入れ替わりの量とヒープの空きから見積もって決める必要があります。

**ハンドルのアクセスには間接参照のコストがある。** 1 万個のオブジェクトの値を合計する処理は、ポインタで持つと 3.3µs、ハンドルで持つと 13.0µs でした。ハンドルの表を引き、世代を確かめる分だけ遅くなります。毎フレーム何万回もアクセスする小さなオブジェクトには向きません。

## 16.7 使いどころ

| 場面 | 理由 |
|---|---|
| **アセットのメモリ**（テクスチャ、メッシュ、音声のデータ） | 大きさがばらばらで、ロードとアンロードを繰り返す。アクセスは「使う前に Get」で済む |
| **長時間プレイで断片化が心配な汎用のデータ** | 定期的に詰めれば、断片化が時間とともに悪化しない |
| **メモリの少ないプラットフォーム** | 空きを1か所に集められるので、メモリを限界まで使える |

向いていない場面もあります。

- **ポインタで互いを参照し合うオブジェクト**：オブジェクトの中にポインタを持たせられない（ハンドルにする必要がある）
- **毎フレーム大量にアクセスする小さなオブジェクト**：ハンドルの間接参照のコストが積み重なる
- **他のスレッドが同時に読んでいるデータ**：デフラグで移動されると壊れる。Pin するか、デフラグを他のスレッドが止まっている間に行う

実際のエンジンでは、GPU のメモリ（テクスチャのヒープ）のデフラグにも同じ考え方が使われます。GPU のメモリの移動は GPU のコピーで行い、ハンドル（リソースの記述子）を書き換えます。

## まとめ

- 断片化を解消するには、使用中のブロックを移動して空きを集める（デフラグ）しかない
- 利用者にはハンドルを渡し、ハンドルの表でブロックの位置を管理すれば、ブロックを自由に移動できる。`Get` のポインタは次のデフラグまで有効
- 再配置可能ヒープの確保は末尾からの切り出し、解放は印を付けるだけ。空きの管理はデフラグに任せる
- 2つのカーソルで先頭から1回たどり、生きているブロックを前に詰める。途中で止めても状態が正しいように、ゴミの範囲を死んだブロックにしておく
- 1フレームの予算を決めて少しずつ詰めれば、全部を詰める大きな停止をなくせる。ただし予算が足りないと追いつかず、かえって悪くなる
- ハンドルのアクセスはポインタの約 4 倍のコストがかかる
