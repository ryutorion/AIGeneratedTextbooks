# 第12章 フリーリストアロケータ（可変サイズ）

[← 前章：プールアロケータ](chapter11.md) ｜ [目次へ戻る](README.md) ｜ [次章：TLSF アロケータ →](chapter13.md)

ここまでのアロケータは、どれも何かの制約と引き換えに速さを得ていました。リニアは個別の解放ができず、スタックは LIFO の順番でしか解放できず、プールは1つの大きさしか扱えません。

本章では、初めて制約のない**汎用のアロケータ**を作ります。大きさがばらばらなブロックを、任意の順番で確保・解放できるアロケータです。`malloc` と同じことができるアロケータを自分で作ることで、汎用アロケータの中で何が起きているのか、なぜ遅くなるのか、なぜ断片化するのかを、手を動かして理解することが本章の目的です。

本章のフリーリストアロケータは、教科書的な実装です。次の[第13章](chapter13.md)では、本章の弱点（空きブロックの探索に時間がかかる）を解決した TLSF を作ります。

## 12.1 原理：可変サイズの空きブロック管理

フリーリストアロケータは、[第11章](chapter11.md)のプールと同じく、空きブロックのリストを持ちます。違いは、**空きブロックの大きさがばらばら**なことです。

```text
メモリ: [使用 100][空き 300][使用 50][空き 80][使用 200][空き 1000 ...]

フリーリスト: → 空き 300 → 空き 80 → 空き 1000 ...
```

- **確保**：リストから、要求を満たす大きさの空きブロックを探す。見つけたブロックが大きすぎれば、余りを切り分けて（**分割**）リストに戻す
- **解放**：ブロックをリストに戻す。このとき、メモリ上で隣り合うブロックも空いていれば、1つにまとめる（**結合**）

プールでは、どの空きブロックでも同じだったので、リストの先頭を取るだけで済みました。フリーリストでは「どの空きブロックを使うか」を選ぶ必要があり、その選び方が速さと断片化を左右します。

## 12.2 ブロックの構造：ヘッダと境界タグ

### ヘッダ

解放するときには、ブロックの大きさを知る必要があります。そこで、ブロックの先頭に**ヘッダ**を置き、大きさと状態（使用中か空きか）を記録します。利用者には、ヘッダの直後のアドレス（ペイロード）を返します。

```text
使用中のブロック: [Header 16][ペイロード ...............][Footer 8]
                             ↑利用者に返すポインタ
空きブロック:     [Header 16][next][prev][未使用 ...      ][Footer 8]
```

ヘッダは 16 バイトにしました。ペイロードがヘッダの直後にあるので、ブロックの先頭が 16 バイト境界なら、ペイロードも 16 バイト境界にそろいます。これで、`malloc` と同じ 16 バイトのアライメントを、追加の詰め物なしで保証できます。ブロックの大きさも 16 の倍数にそろえます。

状態は、0 や 1 ではなく `0xF4EEB10C...`（空き）、`0x05EDB10C...`（使用中）のような**珍しい値**で表しました。解放されたポインタの前にある 16 バイトが、たまたまこれらの値になる可能性は非常に低いので、二重解放や、このアロケータ以外のポインタの解放を、高い確率で見分けられます。

### 境界タグ

解放したブロックの**後ろ**のブロックは、ヘッダの大きさを足せば見つかります。では、**前**のブロックはどうやって見つけるのでしょうか。

ここで使うのが、Knuth が考案した**境界タグ**（boundary tag）という手法です。ブロックの末尾にも大きさ（フッタ）を書いておきます。すると、あるブロックの直前の 8 バイトが「前のブロックのフッタ」になるので、そこから前のブロックの大きさが分かり、前のブロックの先頭が求まります。

```text
[前のブロック ...... |Footer=300][Header|今のブロック ...]
                     ↑ ここを読めば、前のブロックは 300 バイト前から始まると分かる
```

ヘッダとフッタで、1ブロックあたり 24 バイトの管理情報が必要です。小さなブロックでは、この割合が大きくなります。

> **発展：フッタを省く工夫。** dlmalloc などの実装では、使用中のブロックのフッタを省いて、その分をペイロードに使います。前のブロックが空きかどうかを、ヘッダの中の1ビット（「前のブロックは使用中」フラグ）で表しておけば、前が空きのときだけフッタを読めばよいからです。本書では分かりやすさを優先して、すべてのブロックにフッタを置いています。

### 空きブロックのリスト

空きブロックのリストのつなぎ（`next` と `prev`）は、[第11章](chapter11.md)と同じく、空きブロックのペイロードの中に埋め込みます。プールと違って**双方向リスト**にしているのは、結合のときに、リストの途中にあるブロックを O(1) で取り除く必要があるからです。

ヘッダ（16）、つなぎ 2 つ（16）、フッタ（8）を合わせると 40 バイトになり、16 の倍数に切り上げた **48 バイト**が、ブロックの最小の大きさです。

## 12.3 探し方：First-Fit / Next-Fit / Best-Fit

要求を満たす空きブロックが複数あるとき、どれを使うかの方針を3つ実装しました。

| 方針 | 選び方 | 速さ | 断片化 |
|---|---|---|---|
| **First-Fit** | リストの先頭から探し、最初に見つかった十分な大きさのブロック | 速い（早く見つかることが多い） | リストの先頭付近に小さな切れ端がたまりやすい |
| **Next-Fit** | 前回見つけた場所の続きから探す | First-Fit と同程度 | 切れ端がリスト全体に散らばる |
| **Best-Fit** | すべての空きブロックを調べ、十分な大きさのうち最も小さいもの | 遅い（毎回リスト全体を調べる） | 大きな空きブロックを温存できる |

Best-Fit は「ぴったりの大きさ」に近いブロックを使うので、分割したときの余りが小さく、大きな空きブロックを壊しにくいという利点があります。ただし、余りが極端に小さくなりやすく、使えない切れ端を生むという欠点も指摘されています。どの方針が良いかは、確保のパターンによって変わるので、12.8節で実際に測ります。

## 12.4 隣接空きブロックの結合（Coalescing）

ブロックを解放するとき、メモリ上で隣り合うブロックが空いていれば、1つの大きな空きブロックにまとめます。

```text
解放前: [空き 100][使用 200 ← これを解放][空き 300]
解放後: [空き 600                                 ]
```

結合しないと、空きブロックはどんどん細かくなり、合計は十分なのに大きな確保ができない、という外部断片化が急速に進みます。結合こそが、フリーリストアロケータが長く使えるかどうかを決める処理です。

本書の実装では、解放するたびに**すぐに**結合します。その結果、「隣り合う2つの空きブロックは存在しない」という性質（不変条件）が常に成り立ちます。この性質は、後で説明する `Validate` 関数で確かめます。

## 12.5 実装

**`Allocators/include/gmem/FreeListAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

namespace detail {
struct FreeListNode; // 空きブロックのリストのつなぎ（FreeListAllocator.cpp で定義する）
} // namespace detail

// 空きブロックの探し方
enum class FitPolicy : std::uint8_t
{
    FirstFit, // リストの先頭から探し、最初に見つかった十分な大きさのブロックを使う
    NextFit,  // 前回見つけた場所の続きから探す
    BestFit,  // すべて調べ、十分な大きさのうち最も小さいブロックを使う
};

// FreeListAllocator の状態の集計
struct FreeListStats
{
    std::size_t usedBlocks = 0;
    std::size_t freeBlocks = 0;
    std::size_t usedBytes = 0;        // 使用中のブロックの合計（ヘッダなどを含む）
    std::size_t freeBytes = 0;        // 空きブロックの合計
    std::size_t largestFreeBlock = 0; // 最も大きい空きブロック

    // 外部断片化の度合い。0 なら空きが1つにまとまっている。1 に近いほど細切れ
    [[nodiscard]] double Fragmentation() const noexcept
    {
        return freeBytes == 0 ? 0.0
                              : 1.0 - static_cast<double>(largestFreeBlock) / static_cast<double>(freeBytes);
    }
};

//------------------------------------------------------------------------------
// FreeListAllocator
//   大きさのばらばらなブロックを、任意の順番で確保・解放できる汎用のアロケータ。
//   - 確保：空きブロックのリストから十分な大きさのブロックを探し、余りを切り分ける。O(空きブロックの数)
//   - 解放：隣の空きブロックと結合してから、リストに戻す。O(1)
//   - 断片化：起きる。隣どうしの空きを結合して和らげる
//   ブロックの前後にヘッダとフッタ（境界タグ）を置く。スレッドセーフではない。
//------------------------------------------------------------------------------

class FreeListAllocator
{
public:
    static constexpr std::size_t kHeaderSize = 16;   // ブロックの大きさと状態
    static constexpr std::size_t kFooterSize = 8;    // ブロックの大きさ（境界タグ）
    static constexpr std::size_t kGranularity = 16;  // ブロックの大きさと位置の単位
    static constexpr std::size_t kMinBlockSize = 48; // ヘッダ + リストのつなぎ 2 つ + フッタ を切り上げた値

    FreeListAllocator() noexcept = default;
    FreeListAllocator(void* buffer, std::size_t size, FitPolicy policy = FitPolicy::FirstFit) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit FreeListAllocator(ArenaRegion& region, FitPolicy policy = FitPolicy::FirstFit) noexcept;

    FreeListAllocator(FreeListAllocator&& other) noexcept;
    FreeListAllocator& operator=(FreeListAllocator&& other) noexcept;
    FreeListAllocator(const FreeListAllocator&) = delete;
    FreeListAllocator& operator=(const FreeListAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_capacity);
    }

    // すべてを解放し、1つの大きな空きブロックに戻す
    void Reset() noexcept;

    [[nodiscard]] FitPolicy Policy() const noexcept
    {
        return m_policy;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 状態を集計する。空きブロックの数に比例する時間がかかる
    [[nodiscard]] FreeListStats GetStats() const noexcept;

    // 内部の構造が正しいかを、すべてのブロックをたどって確かめる（テストとデバッグ用）
    [[nodiscard]] bool Validate() const noexcept;

    // これまでの確保で、空きブロックを何個調べたかの合計（探し方の比較に使う）
    [[nodiscard]] std::uint64_t SearchSteps() const noexcept
    {
        return m_searchSteps;
    }

private:
    using FreeNode = detail::FreeListNode;

    void Initialize(void* buffer, std::size_t size) noexcept;

    [[nodiscard]] FreeNode* FindFreeBlock(std::size_t blockSize) noexcept;
    void InsertFreeBlock(std::byte* block, std::size_t size) noexcept;
    void RemoveFreeBlock(FreeNode* node) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    FreeNode* m_freeHead = nullptr;
    FreeNode* m_rover = nullptr; // NextFit で、次に探し始める空きブロック
    std::size_t m_freeBlocks = 0;
    std::size_t m_freeBytes = 0;
    std::size_t m_usedBlocks = 0;
    std::uint64_t m_searchSteps = 0;
    FitPolicy m_policy = FitPolicy::FirstFit;
};

} // namespace gmem
```


**`Allocators/src/FreeListAllocator.cpp`**（新規）

```cpp
#include "gmem/FreeListAllocator.h"

#include "gmem/MemoryArena.h"

#include <algorithm>
#include <new>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ブロックの構造
//
//   使用中: [Header 16][ペイロード ............ ][Footer 8]
//   空き:   [Header 16][FreeNode 16][未使用 ...  ][Footer 8]
//
//   Header.size と Footer はブロック全体の大きさ（16 の倍数）。
//   Footer があるので、あるブロックの直前のブロックの先頭を、直前の Footer から求められる（境界タグ）。
//
//   アライメントが 16 より大きい確保では、ペイロードの途中にそろった位置を作り、
//   その直前に「本当のペイロードまで何バイト戻るか」を書いた転送用のヘッダを置く。
//------------------------------------------------------------------------------

namespace detail {

struct FreeListNode
{
    FreeListNode* next;
    FreeListNode* prev;
};

} // namespace detail

namespace {

using FreeNode = detail::FreeListNode;

constexpr std::size_t kHeaderSize = FreeListAllocator::kHeaderSize;
constexpr std::size_t kFooterSize = FreeListAllocator::kFooterSize;

struct Header
{
    std::size_t size; // ブロック全体の大きさ（転送用のヘッダでは、本当のペイロードまでの距離）
    std::size_t tag;  // ブロックの状態を表す決まった値
};
static_assert(sizeof(Header) == kHeaderSize);
static_assert(sizeof(FreeNode) + kHeaderSize + kFooterSize <= FreeListAllocator::kMinBlockSize);

// 状態を表す値。0 や 1 ではなく珍しい値にしておくと、壊れたヘッダや無関係なポインタを見分けやすい
constexpr std::size_t kFreeTag = 0xF4EE'B10C'F4EE'B10Cull;
constexpr std::size_t kUsedTag = 0x05ED'B10C'05ED'B10Cull;
constexpr std::size_t kRedirectTag = 0xA119'4ED0'A119'4ED0ull;

// ヘッダなどは、バイト列の上に placement new で作ったオブジェクト。
// 後でアドレスから触るときは std::launder を通す

Header* HeaderAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<Header*>(block));
}

std::size_t& FooterOf(std::byte* blockEnd) noexcept
{
    return *std::launder(reinterpret_cast<std::size_t*>(blockEnd - kFooterSize));
}

FreeNode* NodeAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<FreeNode*>(block + kHeaderSize));
}

std::byte* BlockOf(const FreeNode* node) noexcept
{
    return const_cast<std::byte*>(reinterpret_cast<const std::byte*>(node)) - kHeaderSize;
}

// ブロックのヘッダとフッタを書く
void WriteBoundaryTags(std::byte* block, std::size_t size, std::size_t tag) noexcept
{
    ::new (block) Header{size, tag};
    ::new (block + size - kFooterSize) std::size_t(size);
}

} // namespace

FreeListAllocator::FreeListAllocator(void* buffer, std::size_t size, FitPolicy policy) noexcept : m_policy(policy)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    Initialize(buffer, size);
}

FreeListAllocator::FreeListAllocator(ArenaRegion& region, FitPolicy policy) noexcept : m_policy(policy)
{
    // コミットしていないメモリにヘッダを書くとアクセス違反になるので、書き込む前に確かめる
    const bool committed = region.CommittedSize() == region.Size();
    GMEM_ASSERT(committed, "FreeListAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
    Initialize(region.Base(), committed ? region.Size() : 0);
}

void FreeListAllocator::Initialize(void* buffer, std::size_t size) noexcept
{
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
    if (m_capacity < kMinBlockSize)
    {
        m_capacity = 0;
    }
    Reset();
}

FreeListAllocator::FreeListAllocator(FreeListAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_freeHead(std::exchange(other.m_freeHead, nullptr)),
      m_rover(std::exchange(other.m_rover, nullptr)),
      m_freeBlocks(std::exchange(other.m_freeBlocks, 0)),
      m_freeBytes(std::exchange(other.m_freeBytes, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0)),
      m_searchSteps(std::exchange(other.m_searchSteps, 0)),
      m_policy(other.m_policy)
{
}

FreeListAllocator& FreeListAllocator::operator=(FreeListAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_freeHead = std::exchange(other.m_freeHead, nullptr);
        m_rover = std::exchange(other.m_rover, nullptr);
        m_freeBlocks = std::exchange(other.m_freeBlocks, 0);
        m_freeBytes = std::exchange(other.m_freeBytes, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
        m_searchSteps = std::exchange(other.m_searchSteps, 0);
        m_policy = other.m_policy;
    }
    return *this;
}

void FreeListAllocator::Reset() noexcept
{
    m_freeHead = nullptr;
    m_rover = nullptr;
    m_freeBlocks = 0;
    m_freeBytes = 0;
    m_usedBlocks = 0;
    if (m_capacity != 0)
    {
        InsertFreeBlock(m_begin, m_capacity); // 全体を1つの空きブロックにする
    }
}

//------------------------------------------------------------------------------
// 空きブロックのリスト（双方向リスト。新しい空きは先頭に入れる）
//------------------------------------------------------------------------------

void FreeListAllocator::InsertFreeBlock(std::byte* block, std::size_t size) noexcept
{
    WriteBoundaryTags(block, size, kFreeTag);
    auto* node = ::new (block + kHeaderSize) FreeNode{m_freeHead, nullptr};
    if (m_freeHead != nullptr)
    {
        m_freeHead->prev = node;
    }
    m_freeHead = node;
    ++m_freeBlocks;
    m_freeBytes += size;
}

void FreeListAllocator::RemoveFreeBlock(FreeNode* node) noexcept
{
    if (node->prev != nullptr)
    {
        node->prev->next = node->next;
    }
    else
    {
        m_freeHead = node->next;
    }
    if (node->next != nullptr)
    {
        node->next->prev = node->prev;
    }
    if (m_rover == node)
    {
        m_rover = node->next; // 次に探し始める場所が消えるので、1つ先に進めておく
    }
    --m_freeBlocks;
    m_freeBytes -= HeaderAt(BlockOf(node))->size;
}

FreeListAllocator::FreeNode* FreeListAllocator::FindFreeBlock(std::size_t blockSize) noexcept
{
    switch (m_policy)
    {
    case FitPolicy::FirstFit:
        for (FreeNode* node = m_freeHead; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                return node;
            }
        }
        return nullptr;

    case FitPolicy::NextFit:
    {
        // 前回の続きからリストの終わりまで探し、見つからなければ先頭から前回の位置まで探す
        FreeNode* start = m_rover != nullptr ? m_rover : m_freeHead;
        for (FreeNode* node = start; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                m_rover = node->next;
                return node;
            }
        }
        for (FreeNode* node = m_freeHead; node != start; node = node->next)
        {
            ++m_searchSteps;
            if (HeaderAt(BlockOf(node))->size >= blockSize)
            {
                m_rover = node->next;
                return node;
            }
        }
        return nullptr;
    }

    case FitPolicy::BestFit:
    {
        FreeNode* best = nullptr;
        std::size_t bestSize = 0;
        for (FreeNode* node = m_freeHead; node != nullptr; node = node->next)
        {
            ++m_searchSteps;
            const std::size_t size = HeaderAt(BlockOf(node))->size;
            if (size >= blockSize && (best == nullptr || size < bestSize))
            {
                best = node;
                bestSize = size;
                if (size == blockSize)
                {
                    break; // ぴったりの大きさより良いものはない
                }
            }
        }
        return best;
    }
    }
    GMEM_UNREACHABLE();
}

//------------------------------------------------------------------------------
// 確保と解放
//------------------------------------------------------------------------------

void* FreeListAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    if (size == 0 || size > m_capacity || alignment > m_capacity)
    {
        return nullptr;
    }

    // アライメントが 16 より大きいときは、ペイロードの中でそろえるための余裕を足す
    const bool overAligned = alignment > kGranularity;
    const std::size_t payloadSize = overAligned ? size + alignment : size;
    if (payloadSize > m_capacity)
    {
        return nullptr;
    }
    const std::size_t blockSize =
        std::max(AlignUp(kHeaderSize + payloadSize + kFooterSize, kGranularity), kMinBlockSize);

    FreeNode* node = FindFreeBlock(blockSize);
    if (node == nullptr)
    {
        return nullptr;
    }

    std::byte* block = BlockOf(node);
    std::size_t foundSize = HeaderAt(block)->size;
    RemoveFreeBlock(node);

    // 余りが空きブロックとして使える大きさなら、切り分けてリストに戻す
    if (foundSize - blockSize >= kMinBlockSize)
    {
        InsertFreeBlock(block + blockSize, foundSize - blockSize);
        foundSize = blockSize;
    }

    WriteBoundaryTags(block, foundSize, kUsedTag);
    ++m_usedBlocks;

    std::byte* payload = block + kHeaderSize;
    if (overAligned)
    {
        // 転送用のヘッダの分（16 バイト）以上あけて、そろった位置を作る
        std::byte* aligned = AlignUp(payload + kHeaderSize, alignment);
        ::new (aligned - kHeaderSize) Header{static_cast<std::size_t>(aligned - payload), kRedirectTag};
        payload = aligned;
    }
    DebugFill(payload, size, kAllocatedFill);
    return payload;
}

void FreeListAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");

    auto* payload = static_cast<std::byte*>(ptr);
    Header* header = HeaderAt(payload - kHeaderSize);
    if (header->tag == kRedirectTag)
    {
        payload -= header->size; // アライメントのためにずらした位置から、本当のペイロードに戻る
        header = HeaderAt(payload - kHeaderSize);
    }
    if (header->tag != kUsedTag) [[unlikely]]
    {
        // 二重解放か、ヘッダが壊れている。リストを壊さないように何もしない
        GMEM_ASSERT(false, "二重解放か、ヘッダが壊れています");
        return;
    }

    std::byte* block = payload - kHeaderSize;
    std::size_t size = header->size;
    DebugFill(payload, size - kHeaderSize - kFooterSize, kFreedFill);
    --m_usedBlocks;

    // 後ろのブロックが空きなら結合する
    std::byte* next = block + size;
    if (next < m_begin + m_capacity && HeaderAt(next)->tag == kFreeTag)
    {
        const std::size_t nextSize = HeaderAt(next)->size;
        RemoveFreeBlock(NodeAt(next));
        size += nextSize;
    }

    // 前のブロックが空きなら結合する。前のブロックの大きさは、直前のフッタから分かる
    if (block > m_begin)
    {
        const std::size_t previousSize = FooterOf(block);
        std::byte* previous = block - previousSize;
        if (HeaderAt(previous)->tag == kFreeTag)
        {
            RemoveFreeBlock(NodeAt(previous));
            block = previous;
            size += previousSize;
        }
    }

    InsertFreeBlock(block, size);
}

//------------------------------------------------------------------------------
// 集計と検証
//------------------------------------------------------------------------------

FreeListStats FreeListAllocator::GetStats() const noexcept
{
    FreeListStats stats;
    stats.usedBlocks = m_usedBlocks;
    stats.freeBlocks = m_freeBlocks;
    stats.freeBytes = m_freeBytes;
    stats.usedBytes = m_capacity - m_freeBytes;
    for (const FreeNode* node = m_freeHead; node != nullptr; node = node->next)
    {
        const std::size_t size = HeaderAt(BlockOf(node))->size;
        stats.largestFreeBlock = std::max(stats.largestFreeBlock, size);
    }
    return stats;
}

bool FreeListAllocator::Validate() const noexcept
{
    // 1. 先頭から順にすべてのブロックをたどる
    std::size_t freeBlocks = 0;
    std::size_t freeBytes = 0;
    std::size_t usedBlocks = 0;
    bool previousWasFree = false;
    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
    {
        const Header* header = HeaderAt(block);
        const std::size_t size = header->size;
        if (size < kMinBlockSize || !IsAligned(size, kGranularity) ||
            size > static_cast<std::size_t>(m_begin + m_capacity - block))
        {
            return false; // 大きさがおかしい
        }
        if (FooterOf(block + size) != size)
        {
            return false; // ヘッダとフッタが一致しない
        }
        if (header->tag == kFreeTag)
        {
            if (previousWasFree)
            {
                return false; // 隣り合う空きブロックが結合されていない
            }
            ++freeBlocks;
            freeBytes += size;
            previousWasFree = true;
        }
        else if (header->tag == kUsedTag)
        {
            ++usedBlocks;
            previousWasFree = false;
        }
        else
        {
            return false; // 知らない状態
        }
        block += size;
    }

    // 2. 空きブロックのリストをたどり、数と大きさとつなぎが一致するか確かめる
    std::size_t listed = 0;
    const FreeNode* previous = nullptr;
    for (const FreeNode* node = m_freeHead; node != nullptr; node = node->next)
    {
        if (node->prev != previous || HeaderAt(BlockOf(node))->tag != kFreeTag)
        {
            return false;
        }
        previous = node;
        ++listed;
    }

    return listed == freeBlocks && freeBlocks == m_freeBlocks && freeBytes == m_freeBytes &&
           usedBlocks == m_usedBlocks;
}

} // namespace gmem
```


### 型を `.cpp` に隠す

ヘッダとつなぎの構造体（`Header`、`FreeListNode`）は、`.cpp` ファイルの中で定義しています。公開ヘッダには、`detail::FreeListNode` の前方宣言だけを置きました。利用者が内部の構造に依存できないようにするためと、ヘッダを変えてもライブラリの利用者を再コンパイルしなくて済むようにするためです。

### オブジェクトの作り方と `std::launder`

ヘッダ、フッタ、つなぎは、バイト列の上に placement new（`::new (block) Header{...}`）で作ります。後でアドレスからそれらに触るときは、`HeaderAt` などの関数の中で `std::launder` を通しています。[第3章](chapter03.md)と[第11章](chapter11.md)で説明した、オブジェクトの生存期間の規則に従うためです。

### `Allocate`

1. 必要なブロックの大きさを計算する：`ヘッダ 16 + 要求 + フッタ 8` を 16 の倍数に切り上げ、48 以上にする
2. 方針に従って空きブロックを探し（`FindFreeBlock`）、リストから取り除く
3. 余りが最小の大きさ（48）以上なら、余りを切り分けて新しい空きブロックにする。48 未満なら、余りも含めて丸ごと使う（内部断片化になる）
4. ヘッダとフッタを「使用中」にして、ペイロードを返す

Next-Fit では、次に探し始める場所（`m_rover`）を覚えておきます。そのブロックが結合などでリストから消えるときは、`RemoveFreeBlock` で `m_rover` を1つ先に進めておく必要があります。これを忘れると、消えたブロックから探し始めてしまいます。こうした「別の場所に覚えている情報との整合性」は、汎用アロケータのバグの温床です。

### `Deallocate`

1. ペイロードの直前のヘッダを読み、状態が「使用中」か確かめる。違えば二重解放か壊れたヘッダなので、何もしない（アサートが有効ならアサートに失敗する）
2. 後ろのブロック（`block + size`）が空きなら、リストから取り除いて結合する
3. 前のブロック（直前のフッタから求める）が空きなら、リストから取り除いて結合する
4. 結合したブロックを、空きとしてリストの先頭に入れる

状態の確認は、アサートではなく**普通の `if` 文**で行っています。Release でも二重解放を検出して無視するので、二重解放のバグがあっても、リストの構造が壊れて全体が動かなくなることはありません。[第8章](chapter08.md)のスタックアロケータと同じ考え方です。

### 大きなアライメント

16 より大きいアライメント（たとえば 64 バイト境界）が要求された場合は、ペイロードに `alignment` バイトの余裕を足してブロックを確保し、ペイロードの中でそろった位置を作ります。そして、その直前の 16 バイトに**転送用のヘッダ**を書きます。

```text
[Header|  余り  |転送 Header: 「本当のペイロードは 80 バイト前」|そろった位置 ......][Footer]
        ↑本当のペイロード                                      ↑利用者に返すポインタ
```

`Deallocate` は、ポインタの直前のヘッダが転送用（`kRedirectTag`）なら、書かれた距離だけ戻って本当のヘッダを読みます。ブロックの構造を変えずに、どんなアライメントにも対応できる、よく使われる手法です。転送用のヘッダのために、そろった位置はペイロードの先頭から 16 バイト以上離して作ります。

### `Validate`

`Validate` は、アロケータの内部の構造が正しいかを、すべてのブロックをたどって確かめる関数です。

- すべてのブロックの大きさが 48 以上、16 の倍数で、メモリの範囲に収まる
- ヘッダとフッタの大きさが一致する
- 状態が「空き」か「使用中」のどちらか
- 隣り合う空きブロックがない（結合の不変条件）
- 空きブロックのリストの数とつなぎが、たどった結果と一致する

全ブロックをたどるので遅く、普段の処理では呼びません。テストで、あらゆる操作の後に呼ぶことで、内部の構造の破壊をその場で見つけます。複雑なデータ構造を持つアロケータには、このような**自己検証**の関数を用意しておくと、デバッグの効率が大きく変わります。

### 書き込む前に確かめる

領域を受け取るコンストラクタでは、領域の全体がコミット済みかを確かめています。最初の実装では、[第9章](chapter09.md)と同じく、委譲コンストラクタでバッファ版のコンストラクタを呼んでから確かめていました。

```cpp
FreeListAllocator::FreeListAllocator(ArenaRegion& region, FitPolicy policy) noexcept
    : FreeListAllocator(region.Base(), region.Size(), policy) // ← ここで最初のヘッダを書き込む
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(), "...");
}
```

ところが、`OnDemand` の領域を渡す Death Test が「期待したメッセージで止まらなかった」と失敗しました。原因は、委譲先のコンストラクタが `Reset` で最初のヘッダを書き込み、**コミットしていないメモリへのアクセス違反**で、アサートより先に止まっていたことでした。第9章のアロケータは作るときにメモリに書き込まないので、この問題が表に出なかったのです。

そこで、確認を書き込みの前に行い、コミットされていなければ容量を 0 として扱うように直しました。Death Test でメッセージまで確かめていたおかげで、「止まったのは正しい理由か」まで検証でき、このバグを見つけられました。

## 12.6 発展：木による空きブロックの管理

フリーリストアロケータの最大の弱点は、空きブロックの探索が**空きブロックの数に比例する時間**（O(n)）がかかることです。空きブロックが数千個になると、確保のたびに数千個を調べることになりかねません。

これを改善する方法の1つが、空きブロックを大きさの順に並べた**平衡二分探索木**（赤黒木など）で管理することです。木なら、「要求以上で最も小さいブロック」（Best-Fit）を O(log n) で見つけられます。dlmalloc は、大きなブロックをこの考え方の木（ビット単位のトライ）で管理しています。木のノードは、リストのつなぎと同じく空きブロックの中に埋め込めます。

ただし、木の実装は複雑で、回転などの処理のために確保と解放の速さが安定しません。ゲームでは、より単純で、確保も解放も**O(1)** で終わることが保証された方法が好まれます。それが次章の **TLSF** です。

## 12.7 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -38,12 +38,13 @@
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
+    <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
@@ -54,12 +55,13 @@
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
+    <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -42,12 +42,13 @@
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
+    <ClCompile Include="FreeListAllocatorTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
```


### テストコード

**`Tests/FreeListAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

using namespace gmem::literals;
using gmem::FitPolicy;

static_assert(gmem::Allocator<gmem::FreeListAllocator>);
static_assert(gmem::OwningAllocator<gmem::FreeListAllocator>);
static_assert(gmem::ResettableAllocator<gmem::FreeListAllocator>);

//------------------------------------------------------------------------------
// 共通テスト（3つの探し方それぞれで）
//------------------------------------------------------------------------------

namespace {

template <FitPolicy Policy>
struct FreeListEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    FreeListEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "FreeList", .size = kCapacity});
        allocator = gmem::FreeListAllocator(*region, Policy);
    }

    ~FreeListEnv()
    {
        EXPECT_TRUE(allocator.Validate()); // どのテストの後でも、内部の構造が壊れていないこと
    }

    gmem::FreeListAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FreeListAllocator allocator;
};

using FreeListEnvs = ::testing::Types<FreeListEnv<FitPolicy::FirstFit>, FreeListEnv<FitPolicy::NextFit>,
                                      FreeListEnv<FitPolicy::BestFit>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(FreeList, AllocatorConformanceTest, FreeListEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 値パラメータ化テスト：同じテストを3つの探し方で実行する
//------------------------------------------------------------------------------

namespace {

std::string PolicyName(const ::testing::TestParamInfo<FitPolicy>& info)
{
    switch (info.param)
    {
    case FitPolicy::FirstFit:
        return "FirstFit";
    case FitPolicy::NextFit:
        return "NextFit";
    case FitPolicy::BestFit:
        return "BestFit";
    }
    return "Unknown";
}

class FreeListAllocatorTest : public ::testing::TestWithParam<FitPolicy>
{
protected:
    alignas(64) std::byte m_buffer[4096]{};
    gmem::FreeListAllocator m_allocator{m_buffer, sizeof(m_buffer), GetParam()};
};

} // namespace

INSTANTIATE_TEST_SUITE_P(Policies, FreeListAllocatorTest,
                         ::testing::Values(FitPolicy::FirstFit, FitPolicy::NextFit, FitPolicy::BestFit), PolicyName);

TEST_P(FreeListAllocatorTest, StartsAsOneFreeBlock)
{
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.freeBytes, sizeof(m_buffer));
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, AllocationSplitsBlock)
{
    void* p = m_allocator.Allocate(100);
    ASSERT_NE(p, nullptr);

    // ヘッダ 16 + 100 + フッタ 8 = 124 → 16 の倍数に切り上げて 128 バイトのブロック
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.usedBlocks, 1u);
    EXPECT_EQ(stats.usedBytes, 128u);
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.freeBytes, sizeof(m_buffer) - 128);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, FreeingAllCoalescesIntoOneBlock)
{
    void* a = m_allocator.Allocate(100);
    void* b = m_allocator.Allocate(200);
    void* c = m_allocator.Allocate(300);

    m_allocator.Deallocate(a);
    m_allocator.Deallocate(c);
    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 2u); // a の場所と、c 以降の場所
    EXPECT_TRUE(m_allocator.Validate());

    m_allocator.Deallocate(b); // 前（a）とも後ろ（c 以降）とも結合する
    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 1u);
    EXPECT_EQ(stats.largestFreeBlock, sizeof(m_buffer));
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, OverAlignedAllocation)
{
    for (std::size_t alignment = 32; alignment <= 512; alignment *= 2)
    {
        void* p = m_allocator.Allocate(40, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        gmem::test::FillPattern(p, 40, 3);
        EXPECT_TRUE(m_allocator.Validate());
        m_allocator.Deallocate(p); // 転送用のヘッダをたどって、正しいブロックを解放する
    }
    EXPECT_EQ(m_allocator.GetStats().freeBytes, sizeof(m_buffer));
}

TEST_P(FreeListAllocatorTest, DoubleFreeIsDetectedAndIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(64);
    void* b = m_allocator.Allocate(64);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a);
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_TRUE(m_allocator.Validate()); // 構造は壊れていない
    m_allocator.Deallocate(b);
}

TEST_P(FreeListAllocatorTest, ExhaustionAndRecovery)
{
    std::vector<void*> blocks;
    while (void* p = m_allocator.Allocate(100))
    {
        blocks.push_back(p);
    }
    EXPECT_EQ(blocks.size(), sizeof(m_buffer) / 128); // 128 バイトのブロックが 32 個
    EXPECT_TRUE(m_allocator.Validate());

    for (void* p : blocks)
    {
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.GetStats().largestFreeBlock, sizeof(m_buffer));
}

TEST_P(FreeListAllocatorTest, FragmentationIsMeasured)
{
    // 128 バイトのブロックを並べ、1つおきに解放すると、空きが細切れになる
    std::vector<void*> blocks;
    for (int i = 0; i < 16; ++i)
    {
        blocks.push_back(m_allocator.Allocate(100));
    }
    for (std::size_t i = 0; i < blocks.size(); i += 2)
    {
        m_allocator.Deallocate(blocks[i]);
    }

    const auto stats = m_allocator.GetStats();
    EXPECT_EQ(stats.freeBlocks, 9u); // 細切れの 8 個 + 末尾の残り
    EXPECT_GT(stats.Fragmentation(), 0.0);
    // 空きの合計は 1KB 以上あるが、128 バイトの空きの中に 200 バイトは入らない
    EXPECT_GT(stats.freeBytes - (sizeof(m_buffer) - 16 * 128), 1000u);
    EXPECT_TRUE(m_allocator.Validate());
}

TEST_P(FreeListAllocatorTest, ResetRestoresOneFreeBlock)
{
    ASSERT_NE(m_allocator.Allocate(300), nullptr);
    ASSERT_NE(m_allocator.Allocate(500), nullptr);
    m_allocator.Reset();

    EXPECT_EQ(m_allocator.GetStats().freeBlocks, 1u);
    EXPECT_EQ(m_allocator.GetStats().usedBlocks, 0u);
    EXPECT_TRUE(m_allocator.Validate());
}

//------------------------------------------------------------------------------
// ランダムなストレステスト：確保と解放を大量に混ぜ、中身と構造が壊れないことを確かめる
//------------------------------------------------------------------------------

TEST_P(FreeListAllocatorTest, RandomStress)
{
    std::vector<std::byte> memory(1_MiB);
    gmem::FreeListAllocator allocator(memory.data(), memory.size(), GetParam());

    struct Live
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<Live> live;
    std::mt19937 rng(2024); // シードを固定して、失敗したときに再現できるようにする

    for (std::uint32_t step = 0; step < 20'000; ++step)
    {
        if (live.empty() || rng() % 100 < 55)
        {
            const std::size_t size = 1 + rng() % 2000;
            const std::size_t alignment = std::size_t{1} << (rng() % 8); // 1 〜 128
            void* p = allocator.Allocate(size, alignment);
            if (p != nullptr)
            {
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                gmem::test::FillPattern(p, size, step);
                live.push_back({p, size, step});
            }
        }
        else
        {
            const std::size_t index = rng() % live.size();
            ASSERT_TRUE(gmem::test::CheckPattern(live[index].ptr, live[index].size, live[index].seed))
                << "step " << step << " でブロックの中身が壊れています";
            allocator.Deallocate(live[index].ptr);
            live[index] = live.back();
            live.pop_back();
        }

        if (step % 1000 == 0)
        {
            ASSERT_TRUE(allocator.Validate()) << "step " << step;
        }
    }

    for (const Live& block : live)
    {
        ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        allocator.Deallocate(block.ptr);
    }
    EXPECT_EQ(allocator.GetStats().freeBlocks, 1u); // 全部解放すれば、1つにまとまる
    EXPECT_TRUE(allocator.Validate());
}

//------------------------------------------------------------------------------
// 探し方による違い
//------------------------------------------------------------------------------

namespace {

// 空きブロックが「大（256）、ちょうど（64）、中（128）」の順にリストに並ぶ状態を作る。
// 間に区切りのブロックを挟んで、空きどうしが結合しないようにする
struct FitScenario
{
    explicit FitScenario(FitPolicy policy) : allocator(buffer, sizeof(buffer), policy)
    {
        void* large = allocator.Allocate(256 - 24);
        separators[0] = allocator.Allocate(8);
        exact = allocator.Allocate(64 - 24);
        separators[1] = allocator.Allocate(8);
        void* medium = allocator.Allocate(128 - 24);
        separators[2] = allocator.Allocate(8);
        rest = allocator.Allocate(4096 - 256 - 64 - 128 - 3 * 48 - 24); // 残りを使い切る（ヘッダとフッタの 24 を引く）

        // リストの先頭に入るので、解放と逆の順番に並ぶ：large → exact → medium
        allocator.Deallocate(medium);
        allocator.Deallocate(exact);
        allocator.Deallocate(large);
        largeBlock = large;
    }

    alignas(64) std::byte buffer[4096]{};
    gmem::FreeListAllocator allocator;
    void* separators[3]{};
    void* exact = nullptr;
    void* rest = nullptr;
    void* largeBlock = nullptr;
};

} // namespace

TEST(FreeListFitTest, FirstFitTakesFirstLargeEnoughBlock)
{
    FitScenario scenario(FitPolicy::FirstFit);
    ASSERT_NE(scenario.rest, nullptr);
    EXPECT_EQ(scenario.allocator.Allocate(64 - 24), scenario.largeBlock); // 先頭の大きなブロックを切り分ける
}

TEST(FreeListFitTest, BestFitTakesSmallestLargeEnoughBlock)
{
    FitScenario scenario(FitPolicy::BestFit);
    ASSERT_NE(scenario.rest, nullptr);
    EXPECT_EQ(scenario.allocator.Allocate(64 - 24), scenario.exact); // ぴったりのブロックを使う
}

TEST(FreeListRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    EXPECT_DEATH(gmem::FreeListAllocator allocator(*region), "Upfront");
}
```


### 共通テストと `Validate`

共通テストは、3つの探し方それぞれで実行します。環境クラスのデストラクタで `Validate` を呼んでいるので、どの共通テストの後でも、内部の構造が壊れていないことが自動的に確かめられます。

### 値パラメータ化テスト

固有のテストは、GoogleTest の**値パラメータ化テスト**で書きました。型ではなく**値**（ここでは `FitPolicy`）をパラメータにして、同じテストを何度も実行する仕組みです。

- `class FreeListAllocatorTest : public ::testing::TestWithParam<FitPolicy>` でフィクスチャを作り、`GetParam()` で値を受け取る
- `TEST_P` でテストを書く
- `INSTANTIATE_TEST_SUITE_P` で、値の一覧（`::testing::Values(...)`）を指定する

最後の引数の `PolicyName` は、テストの名前に付ける文字列を作る関数です。これがないと、テストの名前が `Policies/FreeListAllocatorTest.StartsAsOneFreeBlock/0` のように番号になり、どの方針で失敗したのか分かりにくくなります。

型パラメータ化テスト（[第6章](chapter06.md)）は「型が違うがインターフェースが同じもの」に、値パラメータ化テストは「同じ型で設定が違うもの」に使います。

### ランダムなストレステスト

`RandomStress` は、2 万回の確保と解放をランダムに混ぜて実行します。

- 確保したブロックには、ブロックごとに違う模様を書き込む
- 解放する前に、模様が残っているか確かめる（他のブロックやアロケータの管理情報に上書きされていないか）
- 1000 回ごとに `Validate` を呼ぶ
- 最後に全部を解放し、空きブロックが 1 つにまとまることを確かめる

大きさ（1 〜 2000 バイト）とアライメント（1 〜 128 バイト）もランダムなので、手で書いたテストでは思いつかない組み合わせを大量に試せます。乱数のシードを固定しているので、失敗したときには同じ操作の並びを再現してデバッグできます。分割と結合が絡むアロケータでは、このようなストレステストが非常に有効です。

### 探し方の違いのテスト

`FitScenario` では、空きブロックがリストに「大（256）、ちょうど（64）、中（128）」の順に並ぶ状態を作ります。空きブロックどうしが結合しないように、間に小さな区切りのブロックを挟んでいます。この状態で 64 バイトのブロックを要求すると、First-Fit は先頭の大きなブロックを切り分け、Best-Fit はぴったりのブロックを使うことを確かめます。

## 12.8 ベンチマークと断片化の評価

**`Benchmarks/FreeListAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <vector>

using namespace gmem::literals;
using gmem::FitPolicy;

namespace {

template <FitPolicy Policy>
struct FreeListEnv
{
    FreeListEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "FreeList", .size = 64_MiB, .prefault = true});
        allocator = gmem::FreeListAllocator(*region, Policy);
    }

    gmem::FreeListAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FreeListAllocator allocator;
};

using FirstFitEnv = FreeListEnv<FitPolicy::FirstFit>;
using NextFitEnv = FreeListEnv<FitPolicy::NextFit>;
using BestFitEnv = FreeListEnv<FitPolicy::BestFit>;

// ゲームらしいトレースを再生し、探し方ごとの「1回の確保で調べた空きブロックの数」と
// 「途中の断片化の度合い」を記録する
template <class Env>
void BM_FreeListTraceStats(benchmark::State& state)
{
    static const std::vector<gmem::bench::AllocationOp> trace = gmem::bench::MakeGameLikeTrace();

    Env env;
    gmem::FreeListAllocator& allocator = env.Get();
    std::vector<void*> slots(gmem::bench::TraceDesc{}.maxLive, nullptr);

    std::uint64_t allocations = 0;
    double fragmentationSum = 0.0;
    std::size_t samples = 0;
    std::size_t peakFreeBlocks = 0;
    const std::uint64_t stepsBefore = allocator.SearchSteps();

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < trace.size(); ++i)
        {
            const auto& op = trace[i];
            if (op.kind == gmem::bench::AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = allocator.Allocate(op.size, gmem::kDefaultAlignment);
                ++allocations;
            }
            else
            {
                allocator.Deallocate(slots[op.slot]);
            }

            // 1 万回の操作ごとに断片化の度合いを測る（計測から外す）
            if (i % 10'000 == 5'000)
            {
                state.PauseTiming();
                const auto stats = allocator.GetStats();
                fragmentationSum += stats.Fragmentation();
                peakFreeBlocks = std::max(peakFreeBlocks, stats.freeBlocks);
                ++samples;
                state.ResumeTiming();
            }
        }
    }

    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
    state.counters["steps/alloc"] =
        static_cast<double>(allocator.SearchSteps() - stepsBefore) / static_cast<double>(allocations);
    state.counters["frag%"] = 100.0 * fragmentationSum / static_cast<double>(samples);
    state.counters["freeBlocks"] = static_cast<double>(peakFreeBlocks);
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(FirstFitEnv);
GMEM_ALLOCATOR_BENCHMARKS(NextFitEnv);
GMEM_ALLOCATOR_BENCHMARKS(BestFitEnv);

BENCHMARK_TEMPLATE(BM_FreeListTraceStats, FirstFitEnv)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_FreeListTraceStats, NextFitEnv)->Unit(benchmark::kMillisecond);
BENCHMARK_TEMPLATE(BM_FreeListTraceStats, BestFitEnv)->Unit(benchmark::kMillisecond);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -41,12 +41,13 @@
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
+    <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
```


フリーリストアロケータは解放の順番を問わないので、共通ベンチマークの `GMEM_ALLOCATOR_BENCHMARKS` マクロで、すべての共通ベンチマークを登録できます。3つの探し方それぞれを登録しました。

さらに `BM_FreeListTraceStats` で、ゲームらしいトレースを再生しながら、次の値を記録します。

- `steps/alloc`：1回の確保で、空きブロックをいくつ調べたか
- `frag%`：1万回の操作ごとに測った、断片化の度合いの平均（`1 - 最大の空きブロック ÷ 空きの合計`）
- `freeBlocks`：空きブロックの数の最大値

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="<(MallocEnv|FirstFitEnv|NextFitEnv|BestFitEnv)>" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

中央値（経過時間）をまとめます。

| ベンチマーク | `malloc` | First-Fit | Next-Fit | Best-Fit |
|---|---|---|---|---|
| `BM_AllocDealloc/64` | 62.7 ns | 19.4 ns | 20.8 ns | 20.3 ns |
| `BM_Batch_LIFO/1000` | 67.1 µs | 14.9 µs | 15.7 µs | 15.7 µs |
| `BM_Batch_FIFO/1000` | 66.6 µs | 15.3 µs | 16.0 µs | 15.6 µs |
| `BM_GameLikeTrace` | 6,518 µs | 3,256 µs | 5,183 µs | 14,995 µs |

トレースの統計です。

| 方針 | 調べた空きブロックの数（1回の確保あたり） | 断片化の度合い | 空きブロックの数（最大） |
|---|---|---|---|
| First-Fit | 2.5 | 4.4% | 1,932 |
| Next-Fit | 6.0 | 3.1% | 1,950 |
| Best-Fit | 52.1 | 0.7% | 213 |

### 結果の読み方

**単純なパターンでは `malloc` の約 3〜4.5 倍速い。** 同じ大きさの確保と解放、まとめて確保してまとめて解放するパターンでは、どの方針も同じくらいの速さでした。空きブロックが少ないので、どの方針でもすぐに見つかるからです。

**ゲームらしいトレースでは、方針の差がはっきり出る。** First-Fit は `malloc` の約 2 倍速い一方、Best-Fit は `malloc` の 2 倍以上遅くなりました。原因は「調べた空きブロックの数」です。Best-Fit は、ぴったりのブロックが見つからない限りリスト全体を調べるので、1回の確保で平均 52 個を調べています。First-Fit は平均 2.5 個です。解放したブロックをリストの先頭に入れているので、最近解放された（キャッシュに残っている）ブロックがすぐに見つかるのです。

**Best-Fit は断片化に強い。** Best-Fit の空きブロックの数は最大 213 個で、First-Fit（1,932 個）の約 9 分の 1 でした。大きな空きブロックを温存し、切れ端を作りにくいことが分かります。First-Fit はリストの先頭付近で大きなブロックを次々に切り分けるので、小さな切れ端が大量に生まれます。

**断片化の度合いの数字には注意が必要。** First-Fit の断片化の度合いは 4.4% と小さく見えますが、空きブロックは約 2000 個もあります。この指標は「最大の空きブロック ÷ 空きの合計」なので、64MB の領域の後半に手つかずの巨大な空きブロックがある間は、小さな切れ端がいくら増えても小さな値になります。断片化を評価するときは、1つの指標だけでなく、空きブロックの数や大きさの分布も合わせて見る必要があります。長時間の断片化の評価は、[第29章](chapter29.md)で改めて扱います。

**結論：探索が O(n) であることが根本的な問題。** First-Fit は速いけれど断片化しやすく、Best-Fit は断片化しにくいけれど遅い。このトレードオフは、空きブロックを1本のリストで管理している限り避けられません。次章の TLSF は、空きブロックを大きさごとに分類することで、Best-Fit に近い選び方を O(1) で実現します。

## 12.9 使いどころ

本章のフリーリストアロケータは、主に**学習用**です。汎用アロケータの仕組み（ヘッダ、境界タグ、分割、結合、探し方）と、その弱点（探索の時間、断片化）を理解するためのものです。

実際のゲームで使える場面もあります。

- **確保の回数が少なく、大きさがばらばらなもの**：起動時の設定データ、ツールのデータなど。確保の回数が少なければ、探索の時間は問題になりません
- **空きブロックの数が少ないと分かっている場面**：大きなブロックを少数だけ管理するなら、O(n) でも十分に速い

ゲームの実行中に頻繁に使う汎用アロケータには、次章の TLSF を使いましょう。

## まとめ

- フリーリストアロケータは、大きさのばらばらな空きブロックをリストで管理する汎用のアロケータ。分割と結合で空きブロックを管理する
- ヘッダとフッタ（境界タグ）で、解放したブロックの前後のブロックを O(1) で見つけ、隣り合う空きブロックを結合する
- 状態を珍しい値で記録し、二重解放を Release でも検出して無視する
- 大きなアライメントは、ペイロードの中に転送用のヘッダを置いて実現する
- `Validate` による自己検証と、ランダムなストレステストで、複雑な内部構造の正しさを確かめた。値パラメータ化テストで、3つの探し方に同じテストを当てた
- First-Fit は速いが断片化しやすく、Best-Fit は断片化しにくいが遅い。探索が O(n) であることが根本的な弱点で、次章の TLSF がこれを解決する
