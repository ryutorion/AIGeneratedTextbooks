# 第11章 プールアロケータ

[← 前章：フレームアロケータとダブルバッファアロケータ](chapter10.md) ｜ [目次へ戻る](README.md) ｜ [次章：フリーリストアロケータ →](chapter12.md)

ここまでのアロケータ（リニア、スタック、フレーム）は、どれも「解放の順番」に制約がありました。まとめて捨てるか、LIFO の順番で捨てるかです。しかしゲームには、**いつ消えるか分からないオブジェクト**がたくさんあります。敵、弾、パーティクル、エフェクト、ネットワークのパケット――。生まれるタイミングも消えるタイミングもばらばらです。

こうしたオブジェクトには、多くの場合、もう1つの特徴があります。**同じ型のオブジェクトが大量にある**ことです。弾は何百発も飛び、パーティクルは何万個も舞います。そして同じ型なので、大きさはすべて同じです。

**プールアロケータ**は、この「大きさが同じ」という性質を使って、任意の順番の解放を O(1) で、断片化なしに実現します。本章では、基本のプールアロケータに加えて、型付きのプールと、ぶら下がりポインタを防ぐ**世代付きハンドル**のプールを作ります。

## 11.1 原理：固定サイズブロックとフリーリスト

プールアロケータは、メモリを**同じ大きさのブロック**に区切り、空いているブロックを**フリーリスト**（空きブロックの連結リスト）で管理します。

```text
メモリ: [ブロック0][ブロック1][ブロック2][ブロック3][ブロック4]
状態:    使用中     空き       使用中     空き       空き

フリーリスト: head → ブロック1 → ブロック3 → ブロック4 → null
```

- **確保**：フリーリストの先頭のブロックを取り出す。O(1)
- **解放**：ブロックをフリーリストの先頭に戻す。O(1)。**どのブロックを、どの順番で解放してもよい**
- **断片化**：起きない。すべてのブロックが同じ大きさなので、どの空きブロックでも、どの確保の要求にも使える

[第3章](chapter03.md)の外部断片化は、「大きな確保に使える、連続した空きがない」状態でした。プールでは大きな確保がそもそも存在しないので、外部断片化は原理的に起きません。代わりに、要求がブロックより小さければ、その差が内部断片化になります。

## 11.2 埋め込みフリーリスト

### つなぎをブロックの中に埋め込む

フリーリストの「次の空きブロック」へのつなぎを、どこに記録すればよいでしょうか。別の配列に持つと、そのためのメモリが必要になります。

ここで、プールアロケータの古典的な工夫を使います。**空きブロックは誰も使っていないので、その中身をつなぎの記録に使える**のです。空きブロックの先頭 8 バイトに、次の空きブロックへのポインタを書き込みます。

```text
[ブロック1: next=→ブロック3 | 未使用...][ブロック3: next=→ブロック4 | 未使用...][ブロック4: next=null | ...]
```

ブロックが確保されたら、つなぎの領域も利用者のデータで上書きされてかまいません。その時点で、そのブロックはもうリストにないからです。管理情報のための追加のメモリが**ゼロ**になります。

この方式の制約は、ブロックが少なくともポインタ1つ分（8 バイト）の大きさと、ポインタのアライメント（8 バイト）を持つ必要があることです。

### 遅延初期化

古典的なプールの実装では、作った時点で全ブロックをフリーリストにつなぎます。しかしこれには2つの問題があります。

- 全ブロックに書き込むので、作るのに時間がかかる（[第3章](chapter03.md)のファーストタッチのコストが全ページで発生する）
- [第5章](chapter05.md)の `OnDemand` の領域を使っても、作った時点で全体がコミットされてしまう

本書の実装では、フリーリストを最初は空にしておき、**まだ一度も使っていないブロック**を先頭から順に切り出すようにしました。リニアアロケータとフリーリストの組み合わせです。

```text
[使用中][空き(リスト)][使用中][使用中][ 一度も使っていない ... ]
                                     ↑m_untouchedOffset
```

確保では、まずフリーリストを見て、空なら未使用の領域から切り出します。作った時点では何も書き込まないので、作るのは一瞬で、`OnDemand` の領域なら使った分だけコミットされます。

### 実装

**`Allocators/include/gmem/PoolAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// PoolAllocator
//   同じ大きさのブロック（固定長）だけを扱うアロケータ。
//   - 確保：空きブロックのリスト（フリーリスト）の先頭を取り出す。O(1)
//   - 解放：ブロックをフリーリストの先頭に戻す。O(1)。順番は自由
//   - 断片化：起きない（すべてのブロックが同じ大きさなので、どの空きでも使える）
//   フリーリストのつなぎ（次の空きブロックへのポインタ）は、空きブロックの中に埋め込む。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class PoolAllocator
{
public:
    // blockSize と blockAlignment から、実際のブロックの大きさを計算する。
    // 空きブロックにポインタを埋め込むので、ポインタの大きさとアライメント以上にする
    [[nodiscard]] static constexpr std::size_t ComputeBlockSize(std::size_t blockSize,
                                                                std::size_t blockAlignment) noexcept
    {
        const std::size_t alignment = std::max(blockAlignment, alignof(void*));
        return AlignUp(std::max(blockSize, sizeof(void*)), alignment);
    }

    PoolAllocator() noexcept = default;

    // buffer を blockSize バイトのブロックに分けて使う。バッファはアロケータより長く生きること
    PoolAllocator(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                  std::size_t blockAlignment = kDefaultAlignment) noexcept;

    // 領域を blockSize バイトのブロックに分けて使う。OnDemand の領域なら、使った分だけコミットする
    PoolAllocator(ArenaRegion& region, std::size_t blockSize, std::size_t blockAlignment = kDefaultAlignment) noexcept;

    PoolAllocator(PoolAllocator&& other) noexcept;
    PoolAllocator& operator=(PoolAllocator&& other) noexcept;
    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;

    // Allocator concept のための確保。size と alignment がブロックに収まらなければアサートに失敗し、nullptr を返す
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
        {
            GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
            return nullptr;
        }
        return AllocateBlock();
    }

    // ブロックを1つ確保する。空きがなければ nullptr
    [[nodiscard]] void* AllocateBlock() noexcept
    {
        void* block = nullptr;
        if (m_freeList != nullptr)
        {
            // 1. 解放されたブロックがあれば、それを使う
            block = m_freeList;
            m_freeList = ReadNext(block);
        }
        else if (m_untouchedOffset < m_capacity)
        {
            // 2. まだ一度も使っていないブロックを、先頭から順に切り出す
            const std::size_t end = m_untouchedOffset + m_blockSize;
            if (end > m_committed && !CommitUpTo(end)) [[unlikely]]
            {
                return nullptr;
            }
            block = m_begin + m_untouchedOffset;
            m_untouchedOffset = end;
        }
        else [[unlikely]]
        {
            return nullptr; // 空きがない
        }

        ++m_usedBlocks;
        m_peakUsedBlocks = std::max(m_peakUsedBlocks, m_usedBlocks);
        DebugFill(block, m_blockSize, kAllocatedFill);
        return block;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        GMEM_ASSERT(IsBlockPointer(ptr), "このプールのブロックの先頭ではありません");
        GMEM_ASSERT(m_usedBlocks > 0, "解放の回数が確保の回数より多くなっています");

        DebugFill(ptr, m_blockSize, kFreedFill);
        WriteNext(ptr, m_freeList); // 空きブロックの中に「次の空きブロック」を書き込む
        m_freeList = ptr;
        --m_usedBlocks;
    }

    // ptr が、このプールのブロックの範囲にあれば true（使用中かどうかは問わない）
    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_untouchedOffset);
    }

    // ptr が、このプールのブロックの先頭を指していれば true
    [[nodiscard]] bool IsBlockPointer(const void* ptr) const noexcept
    {
        return Owns(ptr) && static_cast<std::size_t>(PtrDiff(ptr, m_begin)) % m_blockSize == 0;
    }

    // すべてのブロックを空きに戻す。コミットしたメモリはそのまま残す
    void Reset() noexcept;

    [[nodiscard]] std::size_t BlockSize() const noexcept
    {
        return m_blockSize;
    }

    [[nodiscard]] std::size_t BlockAlignment() const noexcept
    {
        return m_blockAlignment;
    }

    // 確保できるブロックの総数
    [[nodiscard]] std::size_t BlockCount() const noexcept
    {
        return m_blockSize == 0 ? 0 : m_capacity / m_blockSize;
    }

    [[nodiscard]] std::size_t UsedBlocks() const noexcept
    {
        return m_usedBlocks;
    }

    [[nodiscard]] std::size_t PeakUsedBlocks() const noexcept
    {
        return m_peakUsedBlocks;
    }

private:
    // 空きブロックの先頭に埋め込んだポインタを読み書きする。
    // 空きブロックにはオブジェクトがないので、memcpy でバイト列としてコピーする（最適化で mov 1 つになる）
    static void* ReadNext(const void* block) noexcept
    {
        void* next = nullptr;
        std::memcpy(&next, block, sizeof(next));
        return next;
    }

    static void WriteNext(void* block, void* next) noexcept
    {
        std::memcpy(block, &next, sizeof(next));
    }

    GMEM_NOINLINE bool CommitUpTo(std::size_t offset) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;        // ブロックに使えるバイト数（blockSize の倍数）
    std::size_t m_blockSize = 0;
    std::size_t m_blockAlignment = 0;
    void* m_freeList = nullptr;        // 解放されたブロックのリストの先頭
    std::size_t m_untouchedOffset = 0; // まだ一度も使っていないブロックの先頭
    std::size_t m_committed = 0;
    std::size_t m_usedBlocks = 0;
    std::size_t m_peakUsedBlocks = 0;
    ArenaRegion* m_region = nullptr;
};

} // namespace gmem
```


**`Allocators/src/PoolAllocator.cpp`**（新規）

```cpp
#include "gmem/PoolAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

PoolAllocator::PoolAllocator(void* buffer, std::size_t bufferSize, std::size_t blockSize,
                             std::size_t blockAlignment) noexcept
{
    GMEM_ASSERT(buffer != nullptr || bufferSize == 0, "バッファが nullptr です");
    GMEM_ASSERT(IsPowerOfTwo(blockAlignment), "blockAlignment は 2 のべき乗であること");

    m_blockAlignment = std::max(blockAlignment, alignof(void*));
    m_blockSize = ComputeBlockSize(blockSize, blockAlignment);

    // 先頭をブロックのアライメントにそろえる。ブロックの大きさはアライメントの倍数なので、
    // 先頭がそろっていれば、すべてのブロックがそろう
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, m_blockAlignment);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    const std::size_t usable = bufferSize > padding ? bufferSize - padding : 0;
    m_capacity = usable / m_blockSize * m_blockSize;
    m_committed = m_capacity;
}

PoolAllocator::PoolAllocator(ArenaRegion& region, std::size_t blockSize, std::size_t blockAlignment) noexcept
    : PoolAllocator(region.Base(), region.Size(), blockSize, blockAlignment)
{
    // 領域の先頭はページ境界にそろっているので、ブロックのアライメントがページサイズ以下なら詰め物は入らない
    m_region = &region;
    m_committed = std::min(region.CommittedSize(), m_capacity);
}

PoolAllocator::PoolAllocator(PoolAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_blockSize(std::exchange(other.m_blockSize, 0)),
      m_blockAlignment(std::exchange(other.m_blockAlignment, 0)),
      m_freeList(std::exchange(other.m_freeList, nullptr)),
      m_untouchedOffset(std::exchange(other.m_untouchedOffset, 0)),
      m_committed(std::exchange(other.m_committed, 0)),
      m_usedBlocks(std::exchange(other.m_usedBlocks, 0)),
      m_peakUsedBlocks(std::exchange(other.m_peakUsedBlocks, 0)),
      m_region(std::exchange(other.m_region, nullptr))
{
}

PoolAllocator& PoolAllocator::operator=(PoolAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_blockSize = std::exchange(other.m_blockSize, 0);
        m_blockAlignment = std::exchange(other.m_blockAlignment, 0);
        m_freeList = std::exchange(other.m_freeList, nullptr);
        m_untouchedOffset = std::exchange(other.m_untouchedOffset, 0);
        m_committed = std::exchange(other.m_committed, 0);
        m_usedBlocks = std::exchange(other.m_usedBlocks, 0);
        m_peakUsedBlocks = std::exchange(other.m_peakUsedBlocks, 0);
        m_region = std::exchange(other.m_region, nullptr);
    }
    return *this;
}

bool PoolAllocator::CommitUpTo(std::size_t offset) noexcept
{
    GMEM_ASSERT(m_region != nullptr);
    if (!m_region->EnsureCommitted(offset))
    {
        return false;
    }
    m_committed = std::min(m_region->CommittedSize(), m_capacity);
    return true;
}

void PoolAllocator::Reset() noexcept
{
    DebugFill(m_begin, m_untouchedOffset, kFreedFill);
    m_freeList = nullptr;
    m_untouchedOffset = 0;
    m_usedBlocks = 0;
}

} // namespace gmem
```


ポイントを説明します。

**`ComputeBlockSize`。** 要求されたブロックの大きさを、つなぎのポインタが入る大きさ（8 バイト）以上にし、アライメント（8 バイト以上）の倍数に切り上げます。ブロックの大きさがアライメントの倍数なら、先頭のブロックがそろっていれば、すべてのブロックがそろいます。`constexpr` なので、使う前にブロックの大きさをコンパイル時に計算できます。

**`ReadNext` / `WriteNext` は `memcpy` を使う。** 空きブロックの中には、C++ のオブジェクトとしての `void*` は存在しません。そこで `*reinterpret_cast<void**>(block) = next` のように書くのは、[第3章](chapter03.md)のオブジェクトの生存期間の規則に照らすと危ういコードです。`std::memcpy` でバイト列としてコピーすれば、規則に違反しません。コンパイラは 8 バイトの `memcpy` を `mov` 命令1つに置き換えるので、速さは変わりません。

**`Allocate` と `AllocateBlock`。** `Allocate(size, alignment)` は `Allocator` concept に合わせたもので、要求がブロックに収まるかを確かめてから `AllocateBlock()` を呼びます。収まらない要求はプログラムの誤りなので、アサートに失敗させてから `nullptr` を返します。型が分かっている場面では、確認の要らない `AllocateBlock()` を直接使えます。

**`Deallocate` での確認。** アサートが有効な構成では、ポインタがプールの範囲にあり、ブロックの先頭を指しているかを確かめます。ブロックの途中のポインタをフリーリストにつなぐと、次の確保で2つのブロックにまたがったメモリを返してしまうからです。この確認には割り算（剰余）が入るので、アサートが無効な構成では行いません。

**二重解放は検出しない。** 同じブロックを2回解放すると、フリーリストに同じブロックが2回つながり、後で2つの確保が同じブロックを受け取ってしまいます。これを確実に検出するには、ブロックごとに「使用中かどうか」を記録する必要があります。基本のプールではそのためのメモリを使わず、代わりに11.5節の世代付きハンドルで、二重解放をはじめとする「消えたオブジェクトへのアクセス」を防ぎます。

**Debug での埋め尽くし。** 解放したブロックは `0xDD` で埋めてから、先頭につなぎのポインタを書き込みます。順番を逆にすると、つなぎが `0xDD` で上書きされてしまいます。

## 11.3 型付きプール `TypedPool<T>`

`PoolAllocator` は型を知らないので、利用者はブロックの大きさを指定し、確保したメモリでコンストラクタを呼び、解放する前にデストラクタを呼ぶ必要があります。この手順を型に合わせてまとめたのが `TypedPool<T>` です。

**`Allocators/include/gmem/TypedPool.h`**（新規）

```cpp
#pragma once

#include "gmem/PoolAllocator.h"

#include <cstddef>
#include <memory>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// TypedPool<T>
//   T 専用のプール。ブロックの大きさとアライメントを T から決め、
//   確保と同時にコンストラクタを、解放と同時にデストラクタを呼ぶ。
//   コンストラクタが例外を投げることは想定しない。
//------------------------------------------------------------------------------

template <class T>
class TypedPool
{
public:
    TypedPool() noexcept = default;

    TypedPool(void* buffer, std::size_t bufferSize) noexcept : m_pool(buffer, bufferSize, sizeof(T), alignof(T)) {}

    explicit TypedPool(ArenaRegion& region) noexcept : m_pool(region, sizeof(T), alignof(T)) {}

    // T を作る。空きがなければ nullptr
    template <class... Args>
    [[nodiscard]] T* Create(Args&&... args)
    {
        void* block = m_pool.AllocateBlock();
        if (block == nullptr)
        {
            return nullptr;
        }
        return std::construct_at(static_cast<T*>(block), std::forward<Args>(args)...);
    }

    // T を壊してブロックを返す。nullptr なら何もしない
    void Destroy(T* object) noexcept
    {
        if (object == nullptr)
        {
            return;
        }
        std::destroy_at(object);
        m_pool.Deallocate(object);
    }

    [[nodiscard]] bool Owns(const T* object) const noexcept
    {
        return m_pool.IsBlockPointer(object);
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_pool.BlockCount();
    }

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_pool.UsedBlocks();
    }

    [[nodiscard]] PoolAllocator& Allocator() noexcept
    {
        return m_pool;
    }

private:
    PoolAllocator m_pool;
};

} // namespace gmem
```


```cpp
gmem::TypedPool<Bullet> bullets(*bulletRegion);

Bullet* bullet = bullets.Create(position, velocity); // 確保 + コンストラクタ
// ...
bullets.Destroy(bullet);                              // デストラクタ + 解放
```

`Create` は可変長テンプレートと完全転送（`std::forward`）で、コンストラクタの引数をそのまま渡します。オブジェクトの構築には[第3章](chapter03.md)の `std::construct_at` を使います。

`TypedPool` では、ブロックの大きさとアライメントが `T` から自動的に決まるので、指定を間違える心配がありません。リニアアロケータやフレームアロケータと違ってデストラクタが呼ばれるので、`std::string` のように自分でメモリを確保している型も置けます。

## 11.4 ポインタではなくインデックスで管理する

`TypedPool` が返すのは生のポインタです。ゲームのコードでは、オブジェクトどうしが互いを参照します。敵がターゲットのプレイヤーを、ミサイルが追尾する敵を、UI が表示するキャラクターを参照します。ここで生のポインタを使うと、**参照先のオブジェクトが消えた後も、ポインタが残ってしまう**という問題が起きます（ぶら下がりポインタ）。

```cpp
missile->target = enemies.Create(...); // ミサイルが敵を追尾する
enemies.Destroy(missile->target);       // 敵が倒された
// ... 次のフレーム ...
Steer(missile, missile->target->position); // 消えた敵を読む！
```

さらに悪いことに、プールは解放したブロックをすぐに再利用するので、`missile->target` が指すブロックには、**別の新しい敵**が入っているかもしれません。クラッシュもせず、ミサイルが突然別の敵を追いかけ始める――そんな不可解なバグになります。

この問題の定番の解決策が、ポインタの代わりに**ハンドル**を使うことです。ハンドルは「プールの何番目のスロットか」を表す小さな値で、プールに問い合わせて初めてポインタになります。プールは問い合わせのときに、そのオブジェクトがまだ生きているかを確かめられます。

ハンドルを使うプールでは、スロットの位置を**番号（インデックス）**で表します。番号を使うと、次の利点もあります。

- **小さい**：32 ビットの番号なら 4 バイト。ポインタの半分で済む
- **保存できる**：番号はアドレスに依存しないので、ファイルに保存したり、ネットワークで送ったりできる
- **プールを移動できる**：メモリを移動しても、番号はそのまま使える（[第16章](chapter16.md)の再配置可能ヒープで重要になる）

フリーリストのつなぎも、ポインタではなく 32 ビットの番号で表します。使用中のスロットには、つなぎの代わりに特別な値 `kAlive` を入れておけば、「スロットが使用中か」も同じ場所で判定できます。

## 11.5 世代付きハンドル

番号だけでは、まだ問題が残ります。敵が倒されてスロット 5 が空き、新しい敵がスロット 5 に入ると、古い敵を指していた「スロット 5」というハンドルで、新しい敵に触れてしまいます。

そこで、各スロットに**世代**（generation）のカウンタを持たせます。スロットのオブジェクトを壊すたびに世代を1つ進め、ハンドルには作ったときの世代を記録しておきます。

```text
スロット5: 世代 3、goblin が生きている
  → ハンドル {index=5, generation=3} を返す

goblin を壊す → スロット5 の世代を 4 に進める

スロット5 に orc を作る → ハンドル {index=5, generation=4} を返す

古いハンドル {5, 3} で Get → 世代が 4 なので不一致 → nullptr
```

ハンドルの世代とスロットの世代が一致し、かつスロットが使用中のときだけ、オブジェクトを返します。古いハンドルは自動的に無効になり、二重の破棄も検出できます。ECS（Entity Component System）のエンティティ ID など、多くのゲームエンジンがこの仕組みを使っています。

**`Allocators/include/gmem/HandlePool.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// PoolHandle
//   HandlePool のオブジェクトを指すハンドル。ポインタの代わりに使う。
//   index：スロットの番号、generation：そのスロットが何代目のオブジェクトか。
//   generation が 0 のハンドルは「何も指さない」ハンドル（既定値）。
//------------------------------------------------------------------------------

struct PoolHandle
{
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    [[nodiscard]] constexpr bool IsNull() const noexcept
    {
        return generation == 0;
    }

    friend constexpr bool operator==(const PoolHandle&, const PoolHandle&) noexcept = default;
};

static_assert(sizeof(PoolHandle) == 8);

//------------------------------------------------------------------------------
// HandlePool<T>
//   T を固定長のスロットに置き、世代付きのハンドルで参照するプール。
//   - 壊したオブジェクトのハンドルで Get すると nullptr が返る（ぶら下がりポインタを防ぐ）
//   - 空きスロットは、ポインタではなく 32 ビットのインデックスでつなぐ
//   オブジェクトの持ち主はプール。プールを壊すと、生きているオブジェクトもすべて壊す。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

template <class T>
class HandlePool
{
    struct Slot
    {
        alignas(T) std::byte storage[sizeof(T)];
        std::uint32_t generation; // 1 から始まり、オブジェクトを壊すたびに増える
        std::uint32_t nextFree;   // 空きなら次の空きスロットの番号、使用中なら kAlive
    };

public:
    // 1 スロットの大きさ。容量の見積もりに使う
    static constexpr std::size_t kSlotSize = sizeof(Slot);

    HandlePool(void* buffer, std::size_t bufferSize) noexcept
    {
        GMEM_ASSERT(buffer != nullptr || bufferSize == 0, "バッファが nullptr です");
        auto* begin = static_cast<std::byte*>(buffer);
        auto* aligned = AlignUp(begin, alignof(Slot));
        const auto padding = static_cast<std::size_t>(aligned - begin);
        const std::size_t usable = bufferSize > padding ? bufferSize - padding : 0;
        const std::size_t count = usable / sizeof(Slot);

        m_slots = reinterpret_cast<Slot*>(aligned); // スロットのオブジェクトは使うときに作る
        m_capacity = static_cast<std::uint32_t>(count < kMaxSlots ? count : kMaxSlots);
    }

    ~HandlePool()
    {
        Clear();
    }

    HandlePool(const HandlePool&) = delete;
    HandlePool& operator=(const HandlePool&) = delete;

    // T を作り、そのハンドルを返す。空きがなければ null のハンドル
    template <class... Args>
    [[nodiscard]] PoolHandle Create(Args&&... args)
    {
        std::uint32_t index = 0;
        if (m_freeHead != kEnd)
        {
            index = m_freeHead; // 1. 空きスロットのリストから取り出す
            m_freeHead = m_slots[index].nextFree;
        }
        else if (m_untouched < m_capacity)
        {
            index = m_untouched++; // 2. まだ使っていないスロットを使う
            std::construct_at(&m_slots[index]);
            m_slots[index].generation = 1;
        }
        else
        {
            return {}; // 空きがない
        }

        Slot& slot = m_slots[index];
        slot.nextFree = kAlive;
        std::construct_at(reinterpret_cast<T*>(slot.storage), std::forward<Args>(args)...);
        ++m_size;
        return {index, slot.generation};
    }

    // ハンドルが指すオブジェクトを壊す。すでに壊れていれば false
    bool Destroy(PoolHandle handle) noexcept
    {
        T* object = Get(handle);
        if (object == nullptr)
        {
            return false;
        }
        std::destroy_at(object);

        Slot& slot = m_slots[handle.index];
        DebugFill(slot.storage, sizeof(slot.storage), kFreedFill);
        // 世代を進めて、古いハンドルを無効にする。0 は null のハンドル用なので飛ばす
        if (++slot.generation == 0)
        {
            slot.generation = 1;
        }
        slot.nextFree = m_freeHead;
        m_freeHead = handle.index;
        --m_size;
        return true;
    }

    // ハンドルが指すオブジェクト。壊れている、または null のハンドルなら nullptr
    [[nodiscard]] T* Get(PoolHandle handle) noexcept
    {
        if (handle.index >= m_untouched)
        {
            return nullptr;
        }
        Slot& slot = m_slots[handle.index];
        if (slot.generation != handle.generation || slot.nextFree != kAlive)
        {
            return nullptr;
        }
        // storage のバイト列から作ったポインタで、construct_at で作ったオブジェクトに触るので launder する
        return std::launder(reinterpret_cast<T*>(slot.storage));
    }

    [[nodiscard]] const T* Get(PoolHandle handle) const noexcept
    {
        return const_cast<HandlePool*>(this)->Get(handle);
    }

    [[nodiscard]] bool IsValid(PoolHandle handle) const noexcept
    {
        return Get(handle) != nullptr;
    }

    // 生きているすべてのオブジェクトについて function(handle, object) を呼ぶ
    template <class Function>
    void ForEach(Function&& function)
    {
        for (std::uint32_t index = 0; index < m_untouched; ++index)
        {
            Slot& slot = m_slots[index];
            if (slot.nextFree == kAlive)
            {
                function(PoolHandle{index, slot.generation}, *std::launder(reinterpret_cast<T*>(slot.storage)));
            }
        }
    }

    // 生きているすべてのオブジェクトを壊す。古いハンドルはすべて無効になる
    void Clear() noexcept
    {
        for (std::uint32_t index = 0; index < m_untouched; ++index)
        {
            if (m_slots[index].nextFree == kAlive)
            {
                Destroy(PoolHandle{index, m_slots[index].generation});
            }
        }
    }

    [[nodiscard]] std::uint32_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] std::uint32_t Capacity() const noexcept
    {
        return m_capacity;
    }

private:
    static constexpr std::uint32_t kEnd = 0xFFFF'FFFF;   // 空きスロットのリストの終わり
    static constexpr std::uint32_t kAlive = 0xFFFF'FFFE; // 使用中のスロットの印
    static constexpr std::size_t kMaxSlots = kAlive;     // 番号に使えるのは kAlive 未満

    Slot* m_slots = nullptr;
    std::uint32_t m_capacity = 0;
    std::uint32_t m_untouched = 0; // まだ一度も使っていないスロットの先頭
    std::uint32_t m_freeHead = kEnd;
    std::uint32_t m_size = 0;
};

} // namespace gmem
```


### `PoolHandle`

`PoolHandle` は、番号と世代の 32 ビットずつ、合計 8 バイトの値です。世代は 1 から始めるので、世代が 0 のハンドル（既定値）は、どのオブジェクトも指さない「null のハンドル」になります。C++20 の `= default` の比較演算子で、`==` も自動的に作っています。

### スロット

`Slot` は、オブジェクトを置く `storage`（`alignas(T)` 付きのバイト配列）と、世代、つなぎ（または `kAlive`）を持つ構造体です。1スロットの大きさは `sizeof(T) + 8` バイト程度になります。

`Create` は、空きスロットのリスト（なければ未使用のスロット）から番号を取り出し、`storage` に `std::construct_at` でオブジェクトを作り、`{番号, 世代}` を返します。

`Destroy` は、ハンドルが有効か確かめ、デストラクタを呼び、世代を進めて、スロットを空きのリストに戻します。世代が 32 ビットを一周して 0 に戻った場合は 1 にします（null のハンドルと区別するため）。1つのスロットで約 43 億回の作り直しをすると、古いハンドルが偶然有効に見える可能性がありますが、ゲームの実用上は問題にならない回数です。

### `std::launder`

`Get` では、`storage` のアドレスから作ったポインタで、`std::construct_at` が作ったオブジェクトに触ります。[第3章](chapter03.md)で説明したとおり、このときは `std::launder` を通す必要があります。特に `HandlePool` では、同じ `storage` にオブジェクトを壊しては作り直すので、`std::launder` がないと、コンストラクタで初期化される `const` のメンバなどをコンパイラが古い値のまま使ってしまうおそれがあります。

### オブジェクトの持ち主

`HandlePool` は、`TypedPool` と違ってオブジェクトの**持ち主**です。プールを壊すと、生きているオブジェクトのデストラクタもすべて呼びます。どのスロットが使用中かを `kAlive` で判定できるので、`ForEach` で生きているオブジェクトをすべて巡回することもできます。スロットは配列に並んでいるので、巡回はメモリを順番に読むことになり、キャッシュに優しい処理です。

## 11.6 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -38,27 +38,31 @@
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
+    <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
+    <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
+    <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
+    <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -47,12 +47,13 @@
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
+    <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocatorConformance.h" />
```


### テストコード

**`Tests/PoolAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/HandlePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TypedPool.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::PoolAllocator>);
static_assert(gmem::OwningAllocator<gmem::PoolAllocator>);
static_assert(gmem::ResettableAllocator<gmem::PoolAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

template <gmem::CommitPolicy Policy>
struct PoolEnv
{
    // 共通テストは 1000 バイトまでの確保と、kMaxAlignment までのアライメントを要求する
    static constexpr std::size_t kBlockSize = 1024;
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 64;
    static constexpr std::size_t kCapacity = 1_MiB;

    PoolEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Pool", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::PoolAllocator(*region, kBlockSize, kMaxAlignment);
    }

    gmem::PoolAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::PoolAllocator allocator;
};

using PoolEnvs = ::testing::Types<PoolEnv<gmem::CommitPolicy::Upfront>, PoolEnv<gmem::CommitPolicy::OnDemand>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Pool, AllocatorConformanceTest, PoolEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// PoolAllocator
//------------------------------------------------------------------------------

static_assert(gmem::PoolAllocator::ComputeBlockSize(1, 1) == 8);   // ポインタを埋め込めるように 8 バイト以上
static_assert(gmem::PoolAllocator::ComputeBlockSize(20, 4) == 24); // アライメント（8 以上）の倍数
static_assert(gmem::PoolAllocator::ComputeBlockSize(20, 16) == 32);
static_assert(gmem::PoolAllocator::ComputeBlockSize(64, 64) == 64);

namespace {

class PoolAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::PoolAllocator m_pool{m_buffer, sizeof(m_buffer), 48, 16};
};

} // namespace

TEST_F(PoolAllocatorTest, BlockGeometry)
{
    EXPECT_EQ(m_pool.BlockSize(), 48u);
    EXPECT_EQ(m_pool.BlockAlignment(), 16u);
    EXPECT_EQ(m_pool.BlockCount(), 1024u / 48u); // 21 個
}

TEST_F(PoolAllocatorTest, FreshBlocksAreHandedOutInOrder)
{
    auto* a = static_cast<std::byte*>(m_pool.AllocateBlock());
    auto* b = static_cast<std::byte*>(m_pool.AllocateBlock());
    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, a + 48); // 最初は先頭から順に切り出す
}

TEST_F(PoolAllocatorTest, FreedBlockIsReusedFirst)
{
    void* a = m_pool.AllocateBlock();
    void* b = m_pool.AllocateBlock();
    ASSERT_NE(m_pool.AllocateBlock(), nullptr);

    m_pool.Deallocate(a);
    m_pool.Deallocate(b);
    // フリーリストはスタックなので、最後に解放したものから使われる
    EXPECT_EQ(m_pool.AllocateBlock(), b);
    EXPECT_EQ(m_pool.AllocateBlock(), a);
}

TEST_F(PoolAllocatorTest, AnyDeallocationOrderWorks)
{
    std::vector<void*> blocks;
    for (std::size_t i = 0; i < m_pool.BlockCount(); ++i)
    {
        blocks.push_back(m_pool.AllocateBlock());
        ASSERT_NE(blocks.back(), nullptr);
    }
    EXPECT_EQ(m_pool.AllocateBlock(), nullptr); // 使い切った

    // 偶数番目、奇数番目の順にばらばらに解放する
    for (std::size_t i = 0; i < blocks.size(); i += 2)
    {
        m_pool.Deallocate(blocks[i]);
    }
    for (std::size_t i = 1; i < blocks.size(); i += 2)
    {
        m_pool.Deallocate(blocks[i]);
    }
    EXPECT_EQ(m_pool.UsedBlocks(), 0u);

    // また全部確保でき、同じブロックの集合が返ってくる
    std::set<void*> original(blocks.begin(), blocks.end());
    std::set<void*> again;
    for (std::size_t i = 0; i < m_pool.BlockCount(); ++i)
    {
        again.insert(m_pool.AllocateBlock());
    }
    EXPECT_EQ(again, original);
}

TEST_F(PoolAllocatorTest, UsedAndPeakBlocks)
{
    void* a = m_pool.AllocateBlock();
    void* b = m_pool.AllocateBlock();
    m_pool.Deallocate(a);

    EXPECT_EQ(m_pool.UsedBlocks(), 1u);
    EXPECT_EQ(m_pool.PeakUsedBlocks(), 2u);
    m_pool.Deallocate(b);
}

TEST_F(PoolAllocatorTest, TooLargeRequestAssertsAndReturnsNull)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;
    EXPECT_EQ(m_pool.Allocate(49, 16), nullptr); // ブロックより大きい
    EXPECT_EQ(m_pool.Allocate(16, 32), nullptr); // アライメントが大きい
    EXPECT_EQ(catcher.Count(), 2);
}

TEST_F(PoolAllocatorTest, DeallocateMisalignedPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    auto* block = static_cast<std::byte*>(m_pool.AllocateBlock());

    gmem::test::ScopedAssertCatcher catcher;
    m_pool.Deallocate(block + 8); // ブロックの途中
    EXPECT_GE(catcher.Count(), 1);
}

TEST_F(PoolAllocatorTest, ResetMakesAllBlocksFree)
{
    for (int i = 0; i < 10; ++i)
    {
        ASSERT_NE(m_pool.AllocateBlock(), nullptr);
    }
    m_pool.Reset();
    EXPECT_EQ(m_pool.UsedBlocks(), 0u);
    EXPECT_EQ(m_pool.AllocateBlock(), m_buffer);
}

TEST_F(PoolAllocatorTest, DebugFillDoesNotBreakFreeList)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* a = static_cast<std::byte*>(m_pool.AllocateBlock());
    EXPECT_EQ(a[0], gmem::kAllocatedFill);
    m_pool.Deallocate(a);
    EXPECT_EQ(a[8], gmem::kFreedFill);  // つなぎのポインタ（先頭 8 バイト）より後ろは 0xDD
    EXPECT_EQ(m_pool.AllocateBlock(), a); // つなぎは壊れていない
#endif
}

TEST(PoolAllocatorRegionTest, OnDemandRegionIsCommittedLazily)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 4_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({
        .name = "Bullets",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::PoolAllocator pool(*region, 64, 16);

    EXPECT_EQ(pool.BlockCount(), 1_MiB / 64);
    EXPECT_EQ(region->CommittedSize(), 0u); // 作っただけでは何もコミットしない

    ASSERT_NE(pool.AllocateBlock(), nullptr);
    EXPECT_EQ(region->CommittedSize(), 64_KiB);
}

//------------------------------------------------------------------------------
// TypedPool<T>
//------------------------------------------------------------------------------

namespace {

struct Enemy
{
    static inline int s_alive = 0;

    std::string name;
    float health;

    Enemy(std::string n, float h) : name(std::move(n)), health(h) { ++s_alive; }
    ~Enemy() { --s_alive; }
};

} // namespace

TEST(TypedPoolTest, CreateAndDestroyCallConstructorAndDestructor)
{
    alignas(Enemy) std::byte buffer[sizeof(Enemy) * 4];
    gmem::TypedPool<Enemy> enemies(buffer, sizeof(buffer));
    EXPECT_EQ(enemies.Capacity(), 4u);

    Enemy* goblin = enemies.Create("goblin", 30.0f);
    Enemy* orc = enemies.Create("orc", 80.0f);
    ASSERT_NE(goblin, nullptr);
    ASSERT_NE(orc, nullptr);
    EXPECT_EQ(goblin->name, "goblin");
    EXPECT_EQ(Enemy::s_alive, 2);
    EXPECT_EQ(enemies.Size(), 2u);

    enemies.Destroy(goblin);
    EXPECT_EQ(Enemy::s_alive, 1);
    enemies.Destroy(orc);
    EXPECT_EQ(Enemy::s_alive, 0);
    EXPECT_EQ(enemies.Size(), 0u);
}

TEST(TypedPoolTest, CreateReturnsNullWhenFull)
{
    alignas(Enemy) std::byte buffer[sizeof(Enemy) * 2];
    gmem::TypedPool<Enemy> enemies(buffer, sizeof(buffer));

    Enemy* a = enemies.Create("a", 1.0f);
    Enemy* b = enemies.Create("b", 1.0f);
    EXPECT_EQ(enemies.Create("c", 1.0f), nullptr);
    EXPECT_EQ(Enemy::s_alive, 2); // 失敗したときはコンストラクタを呼ばない

    enemies.Destroy(a);
    enemies.Destroy(b);
}

//------------------------------------------------------------------------------
// HandlePool<T>
//------------------------------------------------------------------------------

namespace {

class HandlePoolTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[gmem::HandlePool<Enemy>::kSlotSize * 4]{};
    gmem::HandlePool<Enemy> m_enemies{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(HandlePoolTest, CreateAndGet)
{
    EXPECT_EQ(m_enemies.Capacity(), 4u);
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);

    ASSERT_FALSE(goblin.IsNull());
    Enemy* enemy = m_enemies.Get(goblin);
    ASSERT_NE(enemy, nullptr);
    EXPECT_EQ(enemy->name, "goblin");
    EXPECT_EQ(m_enemies.Size(), 1u);
}

TEST_F(HandlePoolTest, NullHandleIsNeverValid)
{
    ASSERT_FALSE(m_enemies.Create("a", 1.0f).IsNull());
    EXPECT_FALSE(m_enemies.IsValid(gmem::PoolHandle{}));
    EXPECT_FALSE(m_enemies.IsValid(gmem::PoolHandle{100, 1})); // 範囲外の番号
}

TEST_F(HandlePoolTest, StaleHandleBecomesInvalid)
{
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);
    EXPECT_TRUE(m_enemies.Destroy(goblin));

    // 壊したオブジェクトのハンドルは、ポインタと違って「無効」と分かる
    EXPECT_EQ(m_enemies.Get(goblin), nullptr);
    EXPECT_FALSE(m_enemies.Destroy(goblin)); // 二重の破棄も検出できる
}

TEST_F(HandlePoolTest, ReusedSlotGetsNewGeneration)
{
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);
    m_enemies.Destroy(goblin);
    const gmem::PoolHandle orc = m_enemies.Create("orc", 80.0f);

    EXPECT_EQ(orc.index, goblin.index);           // 同じスロットが使い回された
    EXPECT_EQ(orc.generation, goblin.generation + 1); // 世代は違う
    EXPECT_EQ(m_enemies.Get(goblin), nullptr);    // 古いハンドルで新しいオブジェクトに触れない
    EXPECT_EQ(m_enemies.Get(orc)->name, "orc");
}

TEST_F(HandlePoolTest, ReturnsNullHandleWhenFull)
{
    for (int i = 0; i < 4; ++i)
    {
        ASSERT_FALSE(m_enemies.Create("e", 1.0f).IsNull());
    }
    EXPECT_TRUE(m_enemies.Create("overflow", 1.0f).IsNull());
}

TEST_F(HandlePoolTest, ForEachVisitsOnlyLiveObjects)
{
    const auto a = m_enemies.Create("a", 1.0f);
    const auto b = m_enemies.Create("b", 2.0f);
    const auto c = m_enemies.Create("c", 3.0f);
    m_enemies.Destroy(b);

    std::vector<std::string> names;
    m_enemies.ForEach([&](gmem::PoolHandle handle, Enemy& enemy) {
        EXPECT_EQ(m_enemies.Get(handle), &enemy);
        names.push_back(enemy.name);
    });
    EXPECT_EQ(names, (std::vector<std::string>{"a", "c"}));
    (void)a;
    (void)c;
}

TEST(HandlePoolLifetimeTest, DestructorDestroysLiveObjects)
{
    alignas(64) std::byte buffer[gmem::HandlePool<Enemy>::kSlotSize * 4];
    {
        gmem::HandlePool<Enemy> enemies(buffer, sizeof(buffer));
        (void)enemies.Create("a", 1.0f);
        (void)enemies.Create("b", 1.0f);
        EXPECT_EQ(Enemy::s_alive, 2);
    }
    EXPECT_EQ(Enemy::s_alive, 0); // プールが壊れるときに、残っていたオブジェクトも壊される
}
```


### 共通テスト

共通テストは、最大 1000 バイトの確保と、指定した最大のアライメントを要求します。そこで、環境クラスでは 1024 バイト、64 バイト境界のブロックのプールを作っています。プールは解放の順番を問わないので `kCanDeallocate = true` で、共通テストのすべての項目が実行されます。

### 固有のテスト

| テスト | 確かめること |
|---|---|
| `ComputeBlockSize`（`static_assert`） | ブロックが 8 バイト以上、アライメントの倍数になる |
| `FreshBlocksAreHandedOutInOrder` | 最初は先頭から順に切り出す（遅延初期化） |
| `FreedBlockIsReusedFirst` | フリーリストはスタックなので、最後に解放したブロックから使われる |
| `AnyDeallocationOrderWorks` | 全ブロックを使い切り、ばらばらの順に解放しても、また全部を確保できる |
| `TooLargeRequestAssertsAndReturnsNull` | ブロックに収まらない要求はアサートに失敗し、`nullptr` |
| `DeallocateMisalignedPointerAsserts` | ブロックの途中のポインタの解放を検出する |
| `DebugFillDoesNotBreakFreeList` | `0xDD` で埋めても、つなぎは壊れない |
| `OnDemandRegionIsCommittedLazily` | 作っただけではコミットせず、最初の確保で 64KB がコミットされる |
| `CreateAndDestroyCallConstructorAndDestructor` | `TypedPool` がコンストラクタとデストラクタを呼ぶ |
| `StaleHandleBecomesInvalid` | 壊したオブジェクトのハンドルは無効になり、二重の破棄も検出できる |
| `ReusedSlotGetsNewGeneration` | 使い回したスロットは世代が変わり、古いハンドルで新しいオブジェクトに触れない |
| `DestructorDestroysLiveObjects` | `HandlePool` が壊れるとき、残っていたオブジェクトも壊す |

`AnyDeallocationOrderWorks` は、プールの最も大切な性質（任意の順番で解放でき、空きが失われない）を確かめるテストです。全ブロックの集合を `std::set` に入れて、解放の前後で同じブロックが返ってくることを比べています。

## 11.7 ベンチマーク

**`Benchmarks/PoolAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/HandlePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

// 64 バイトのブロックのプール
struct PoolEnv
{
    PoolEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Pool", .size = 64_MiB, .prefault = true});
        allocator = gmem::PoolAllocator(*region, 64, 16);
    }

    gmem::PoolAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::PoolAllocator allocator;
};

//------------------------------------------------------------------------------
// パーティクル：64 バイトのオブジェクトが kLive 個生きていて、
// 毎フレーム、ランダムに選んだ 10% が消え、同じ数が新しく生まれる。
//------------------------------------------------------------------------------

constexpr std::size_t kLive = 10'000;
constexpr std::size_t kTurnover = kLive / 10;

struct Particle
{
    float position[3];
    float velocity[3];
    float life;
    std::uint32_t color;
    std::byte padding[32];
};
static_assert(sizeof(Particle) == 64);

const std::vector<std::uint32_t>& GetVictims()
{
    // 各フレームで消すパーティクルの番号（同じフレームの中では重複しない）
    static const std::vector<std::uint32_t> victims = [] {
        std::vector<std::uint32_t> result;
        std::mt19937 rng(9);
        std::vector<std::uint32_t> order(kLive);
        for (int frame = 0; frame < 64; ++frame)
        {
            for (std::uint32_t i = 0; i < kLive; ++i)
            {
                order[i] = i;
            }
            std::shuffle(order.begin(), order.end(), rng);
            result.insert(result.end(), order.begin(), order.begin() + kTurnover);
        }
        return result;
    }();
    return victims;
}

template <class Env>
void BM_Particles(benchmark::State& state)
{
    const auto& victims = GetVictims();
    Env env;
    auto& allocator = env.Get();
    std::vector<Particle*> particles(kLive);
    for (auto& p : particles)
    {
        p = static_cast<Particle*>(allocator.Allocate(sizeof(Particle), alignof(Particle)));
    }

    std::size_t cursor = 0;
    for (auto _ : state)
    {
        for (std::size_t i = 0; i < kTurnover; ++i)
        {
            const std::uint32_t victim = victims[cursor + i];
            allocator.Deallocate(particles[victim]);
            particles[victim] = static_cast<Particle*>(allocator.Allocate(sizeof(Particle), alignof(Particle)));
            particles[victim]->life = 1.0f;
        }
        cursor = (cursor + kTurnover) % victims.size();

        // 生きているパーティクルを更新する（確保した後のアクセスの速さも含めて測る）
        float total = 0.0f;
        for (Particle* p : particles)
        {
            p->life -= 0.01f;
            total += p->life;
        }
        benchmark::DoNotOptimize(total);
    }
    for (Particle* p : particles)
    {
        allocator.Deallocate(p);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kTurnover));
}

// HandlePool：ポインタの代わりにハンドルで持つ
void BM_Particles_HandlePool(benchmark::State& state)
{
    const auto& victims = GetVictims();
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 128_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Handles", .size = 64_MiB, .prefault = true});
    gmem::HandlePool<Particle> pool(region->Base(), region->Size());

    std::vector<gmem::PoolHandle> particles(kLive);
    for (auto& handle : particles)
    {
        handle = pool.Create();
    }

    std::size_t cursor = 0;
    for (auto _ : state)
    {
        for (std::size_t i = 0; i < kTurnover; ++i)
        {
            const std::uint32_t victim = victims[cursor + i];
            pool.Destroy(particles[victim]);
            particles[victim] = pool.Create();
            pool.Get(particles[victim])->life = 1.0f;
        }
        cursor = (cursor + kTurnover) % victims.size();

        float total = 0.0f;
        for (const gmem::PoolHandle handle : particles)
        {
            Particle* p = pool.Get(handle); // ハンドルからポインタへの変換（世代の確認）が毎回入る
            p->life -= 0.01f;
            total += p->life;
        }
        benchmark::DoNotOptimize(total);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kTurnover));
}

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_FIFO;
using gmem::bench::BM_Batch_LIFO;
using gmem::bench::BM_ListTraversal;
using gmem::bench::MallocEnv;

// プールは解放の順番を問わないので、FIFO も測れる。大きさは 64 バイトに固定する
BENCHMARK_TEMPLATE(BM_AllocDealloc, PoolEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, PoolEnv)->Arg(1000);
BENCHMARK_TEMPLATE(BM_Batch_FIFO, PoolEnv)->Arg(1000);

BENCHMARK_TEMPLATE(BM_Particles, MallocEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_Particles, PoolEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_Particles_HandlePool)->Unit(benchmark::kMicrosecond);

BENCHMARK_TEMPLATE(BM_ListTraversal, PoolEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -45,12 +45,13 @@
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
+    <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
   </ItemGroup>
```


共通ベンチマークのうち、大きさを 64 バイトに固定した `BM_AllocDealloc` と、`BM_Batch_LIFO`、`BM_Batch_FIFO` を測ります。プールは解放の順番を問わないので、これまでのアロケータでは測れなかった FIFO も測れます。

本章の中心は `BM_Particles` です。64 バイトのパーティクルが 1 万個生きていて、毎フレーム、ランダムに選んだ 10%（1000 個）が消え、同じ数が新しく生まれます。その後、全パーティクルを更新します。確保と解放の速さだけでなく、確保した後のアクセスの速さも含めて測ります。`HandlePool` 版では、パーティクルをハンドルで持ち、更新のたびに `Get` でポインタに変換します。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="<PoolEnv>|BM_Particles|BM_AllocDealloc<MallocEnv>/64|Batch_(LIFO|FIFO)<MallocEnv>|ListTraversal" --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

| ベンチマーク | `MallocEnv` | `PoolEnv` |
|---|---|---|
| `BM_AllocDealloc/64` | 22.6 ns | 2.92 ns |
| `BM_Batch_LIFO/1000` | 27.1 µs | 3.94 µs（cv 34%） |
| `BM_Batch_FIFO/1000` | 27.5 µs | 3.45 µs |
| `BM_ListTraversal/200000`（たどる時間） | 1,565 µs | 346 µs |

パーティクルのフレームあたりの時間です。

| 方式 | 中央値 |
|---|---|
| `malloc` / `free` | 61.7 µs |
| `PoolAllocator` | 20.4 µs |
| `HandlePool` | 21.6 µs |

**確保と解放は 7〜8 倍速い。** プールの確保と解放の組は約 3ns で、これまでのアロケータの中で最も速い部類です。フリーリストの先頭を付け替えるだけなので、リニアアロケータとほとんど変わりません。しかも、リニアアロケータと違って任意の順番で解放できます。

今回の実行では、`malloc` の値が[第6章](chapter06.md)や[第7章](chapter07.md)のときより速く出ました（`BM_Batch_LIFO` が 65µs から 27µs に）。同じプログラムでも、OS やヒープの状態によって `malloc` の速さは大きく変わります。比べるときは、必ず同じ実行の中の値を使いましょう。

**パーティクルは約 3 倍速い。** このベンチマークの時間の多くは、1 万個のパーティクルの更新です。プールのパーティクルは1つの連続した領域に詰まっているので、更新のループがキャッシュに乗りやすく、確保した後のアクセスも速くなります。`BM_ListTraversal` でも、プールのノードはリニアアロケータとほぼ同じように速くたどれました（同じ実行の `LinearEnv` は 297µs）。

**ハンドルのコストは小さい。** `HandlePool` は、更新のたびに世代を確かめる分だけ遅くなりますが、差は約 6% でした。ぶら下がりポインタのバグを構造的に防げることを考えると、十分に割に合うコストです。

## 11.8 使いどころ

### 向いている場面

| 場面 | 使うクラス |
|---|---|
| 弾、パーティクル、エフェクトなど、同じ型が大量にあり、頻繁に生まれて消える | `TypedPool<T>` |
| 敵、アイテムなど、他のオブジェクトから参照される | `HandlePool<T>` |
| ECS のエンティティやコンポーネント | `HandlePool<T>`（ハンドルがエンティティ ID になる） |
| 連結リストや木のノード | `PoolAllocator`（ノードの大きさのブロック） |
| 同じ大きさのバッファ（ネットワークのパケットなど） | `PoolAllocator` |

### 向いていない場面

- **大きさがばらばらな確保**：1つのプールは1つの大きさしか扱えません。大きさごとにプールを用意する方法は[第15章](chapter15.md)のサイズクラスアロケータで扱います
- **最大数の見積もりが難しいもの**：プールは作るときに容量が決まります。[第5章](chapter05.md)の `OnDemand` の領域を使えば、予約だけを大きくしてコミットを使った分だけにできますが、予算の上限は決まります
- **複数のスレッドから使う場面**：本章のプールはスレッドセーフではありません。[第20章](chapter20.md)でロックフリーのプールを作ります

### 生のポインタかハンドルか

`TypedPool` の生のポインタは最も速く、使い方も簡単です。オブジェクトの寿命を1か所で管理していて、他から長く参照されない場合（パーティクルシステムの中だけで使うパーティクルなど）に向いています。

オブジェクトが他のシステムから参照され、参照する側が「いつ消えるか」を知らない場合は、`HandlePool` を使いましょう。ハンドルは「消えたかもしれない」ことを型で表現できるので、`Get` が `nullptr` を返したら参照をやめる、という安全なコードが自然に書けます。

## まとめ

- プールアロケータは、同じ大きさのブロックをフリーリストで管理する。確保も解放も O(1) で、任意の順番で解放でき、断片化しない
- フリーリストのつなぎは空きブロックの中に埋め込むので、管理情報の追加のメモリはゼロ。つなぎの読み書きは `memcpy` で行う
- フリーリストと未使用領域の切り出しを組み合わせた遅延初期化で、作るのを一瞬にし、`OnDemand` の領域と組み合わせられるようにした
- `TypedPool<T>` で、コンストラクタとデストラクタの呼び出しをまとめた
- `HandlePool<T>` では、32 ビットの番号と世代でオブジェクトを参照する。消えたオブジェクトのハンドルは自動的に無効になり、ぶら下がりポインタを防げる
- 確保と解放の組は約 3ns。パーティクルのベンチマークでは `malloc` の約 3 倍速く、ハンドルのコストは約 6% だった
