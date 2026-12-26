# 第9章 ダブルエンドスタックアロケータ

[← 前章：スタックアロケータ](chapter08.md) ｜ [目次へ戻る](README.md) ｜ [次章：フレームアロケータとダブルバッファアロケータ →](chapter10.md)

[第8章](chapter08.md)の最後に、スタックアロケータが苦手な場面を挙げました。**寿命の違う2種類のデータを、交互に確保する**場面です。

レベルのロードを例に考えます。アセットを1つずつ、次の手順でロードするとします。

1. ファイルの中身を読み込むバッファを確保する（一時データ）
2. 中身を解析して、ゲームで使う形のデータを確保する（永続データ）
3. ファイルのバッファを解放する

1つのスタックで行うと、2 の永続データが 1 の一時データの**上**に積まれてしまうので、3 で一時データを解放できません（LIFO の違反）。一時データを解放しないまま次のアセットに進むと、レベルの全ファイルの中身がメモリに残ってしまいます。

**ダブルエンドスタックアロケータ**は、1つのメモリの**両端**から、2つのスタックを向かい合わせに伸ばすことで、この問題を解決します。永続データを片方の端に、一時データをもう片方の端に積めば、それぞれのスタックの中では LIFO が保たれます。

## 9.1 原理：両端から伸びる2本のスタック

```text
先頭（低いアドレス）                                     末尾（高いアドレス）
[永続1|永続2|永続3|→         空き          ←|一時]
                  ↑lower                    ↑upper
         下のスタック（上へ伸びる）      上のスタック（下へ伸びる）
```

- **下のスタック**（`StackEnd::Lower`）：先頭から、アドレスが大きくなる方向へ伸びる
- **上のスタック**（`StackEnd::Upper`）：末尾から、アドレスが小さくなる方向へ伸びる
- 2つのスタックの間が空き領域。どちらのスタックもこの空きを使える
- 2つのスタックがぶつかったら、どちらの確保も失敗する

この構造の利点は、**2つのスタックが空き領域を共有する**ことです。2つのスタックアロケータに別々の領域を与えると、それぞれの大きさを事前に決める必要があり、片方が足りないのにもう片方が余る、ということが起きます。ダブルエンドスタックなら、合計が収まる限り、どちらがどれだけ使ってもかまいません。

メモリの少ない家庭用ゲーム機の時代から使われてきた古典的な手法で、Jason Gregory『Game Engine Architecture』でも紹介されています。

## 9.2 実装

第8章のスタックアロケータはリニアアロケータの上に作りましたが、上のスタックは**下へ**伸びるので、リニアアロケータをそのまま使えません。そこで、本章のアロケータは、両方向への切り出しを自分で実装します。管理情報には、第8章と同じフッタを使います。

**`Allocators/include/gmem/DoubleEndedStackAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <new>

namespace gmem {

class ArenaRegion;

// ダブルエンドスタックのどちらの端か
enum class StackEnd : std::uint8_t
{
    Lower, // 先頭（低いアドレス）から上へ伸びるスタック
    Upper, // 末尾（高いアドレス）から下へ伸びるスタック
};

//------------------------------------------------------------------------------
// DoubleEndedStackAllocator
//   1つのメモリの両端から、2つのスタックを向かい合わせに伸ばすアロケータ。
//   それぞれのスタックは、第8章のスタックアロケータと同じく LIFO の順番で解放できる。
//   2つのスタックがぶつかるまで、空き領域をどちらにでも使える。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class DoubleEndedStackAllocator
{
    struct Footer;

public:
    struct Marker
    {
        std::size_t offset;
        const Footer* top;
    };

    // 片方の端だけを、普通のアロケータ（Allocator concept）として見せるクラス
    class View;

    static constexpr std::size_t kFooterSize = 3 * sizeof(void*);

    DoubleEndedStackAllocator() noexcept = default;
    DoubleEndedStackAllocator(void* buffer, std::size_t size) noexcept;

    // 上のスタックは末尾から使うので、先頭から順にコミットする OnDemand の領域は使えない。
    // Upfront の領域（全体がコミット済み）を渡すこと。
    explicit DoubleEndedStackAllocator(ArenaRegion& region) noexcept;

    // ムーブすると、ムーブ元から作った View は使えなくなる
    DoubleEndedStackAllocator(DoubleEndedStackAllocator&& other) noexcept;
    DoubleEndedStackAllocator& operator=(DoubleEndedStackAllocator&& other) noexcept;
    DoubleEndedStackAllocator(const DoubleEndedStackAllocator&) = delete;
    DoubleEndedStackAllocator& operator=(const DoubleEndedStackAllocator&) = delete;

    [[nodiscard]] void* Allocate(StackEnd end, std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        return end == StackEnd::Lower ? AllocateLower(size, alignment) : AllocateUpper(size, alignment);
    }

    // end のスタックで最後に確保したブロックを解放する。それ以外はアサートに失敗し、何もしない
    void Deallocate(StackEnd end, void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return Owns(StackEnd::Lower, ptr) || Owns(StackEnd::Upper, ptr);
    }

    // ptr が end のスタックの使用中の範囲にあれば true
    [[nodiscard]] bool Owns(StackEnd end, const void* ptr) const noexcept
    {
        return end == StackEnd::Lower ? IsInRange(ptr, m_begin, m_lower)
                                      : IsInRange(ptr, m_begin + m_upper, m_capacity - m_upper);
    }

    [[nodiscard]] Marker GetMarker(StackEnd end) const noexcept
    {
        return end == StackEnd::Lower ? Marker{m_lower, m_lowerTop} : Marker{m_upper, m_upperTop};
    }

    void RewindTo(StackEnd end, const Marker& marker) noexcept;

    // 片方のスタックだけを空にする
    void Reset(StackEnd end) noexcept
    {
        RewindTo(end, end == StackEnd::Lower ? Marker{0, nullptr} : Marker{m_capacity, nullptr});
    }

    // 両方のスタックを空にする
    void ResetAll() noexcept
    {
        Reset(StackEnd::Lower);
        Reset(StackEnd::Upper);
    }

    [[nodiscard]] View GetView(StackEnd end) noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // end のスタックの使用中のバイト数（フッタと詰め物を含む）
    [[nodiscard]] std::size_t Used(StackEnd end) const noexcept
    {
        return end == StackEnd::Lower ? m_lower : m_capacity - m_upper;
    }

    // 2つのスタックの間の空き
    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_upper - m_lower;
    }

    // 2つのスタックの使用量の合計の、これまでの最大値
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_peak;
    }

private:
    // ブロックのそばに置く管理情報（第8章のフッタと同じ）
    struct Footer
    {
        std::size_t before;     // このブロックを確保する前の位置
        const Footer* previous; // 同じスタックの1つ前のブロックのフッタ
        void* block;            // このブロックの先頭
    };
    static_assert(sizeof(Footer) == kFooterSize);

    // [offset, limit) の中で、offset から上へ size バイトを切り出す。成功するとブロックの位置を返し、offset を進める
    [[nodiscard]] bool BumpUp(std::size_t& offset, std::size_t size, std::size_t alignment, std::size_t limit,
                              std::size_t& blockOffset) const noexcept
    {
        const std::size_t padding = AlignmentPadding(m_begin + offset, alignment);
        const std::size_t remaining = limit - offset;
        if (padding > remaining || size > remaining - padding)
        {
            return false;
        }
        blockOffset = offset + padding;
        offset = blockOffset + size;
        return true;
    }

    // [limit, offset) の中で、offset から下へ size バイトを切り出す。成功するとブロックの位置を返し、offset を下げる
    [[nodiscard]] bool BumpDown(std::size_t& offset, std::size_t size, std::size_t alignment, std::size_t limit,
                                std::size_t& blockOffset) const noexcept
    {
        const std::size_t remaining = offset - limit;
        if (size > remaining)
        {
            return false;
        }
        const std::size_t candidate = offset - size;
        // 下へ伸ばすときは、アドレスをアライメントの倍数に「切り下げる」
        const std::size_t padding = ToAddress(m_begin + candidate) & (alignment - 1);
        if (padding > candidate - limit)
        {
            return false;
        }
        blockOffset = candidate - padding;
        offset = blockOffset;
        return true;
    }

    void* AllocateLower(std::size_t size, std::size_t alignment) noexcept
    {
        std::size_t offset = m_lower;
        std::size_t blockOffset = 0;
        std::size_t footerOffset = 0;
        // ブロックの後ろにフッタを置く。どちらかが入らなければ、何も変えずに失敗する
        if (!BumpUp(offset, size, alignment, m_upper, blockOffset) ||
            !BumpUp(offset, sizeof(Footer), alignof(Footer), m_upper, footerOffset)) [[unlikely]]
        {
            return nullptr;
        }

        void* block = m_begin + blockOffset;
        m_lowerTop = ::new (m_begin + footerOffset) Footer{m_lower, m_lowerTop, block};
        m_lower = offset;
        UpdatePeak();
        DebugFill(block, size, kAllocatedFill);
        return block;
    }

    void* AllocateUpper(std::size_t size, std::size_t alignment) noexcept
    {
        std::size_t offset = m_upper;
        std::size_t blockOffset = 0;
        std::size_t footerOffset = 0;
        // 下へ伸びるので、ブロックの下（低いアドレス側）にフッタを置く
        if (!BumpDown(offset, size, alignment, m_lower, blockOffset) ||
            !BumpDown(offset, sizeof(Footer), alignof(Footer), m_lower, footerOffset)) [[unlikely]]
        {
            return nullptr;
        }

        void* block = m_begin + blockOffset;
        m_upperTop = ::new (m_begin + footerOffset) Footer{m_upper, m_upperTop, block};
        m_upper = offset;
        UpdatePeak();
        DebugFill(block, size, kAllocatedFill);
        return block;
    }

    void UpdatePeak() noexcept
    {
        const std::size_t used = m_lower + (m_capacity - m_upper);
        if (used > m_peak)
        {
            m_peak = used;
        }
    }

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_lower = 0; // 下のスタックの終わり（先頭からのバイト数）
    std::size_t m_upper = 0; // 上のスタックの始まり（先頭からのバイト数）
    std::size_t m_peak = 0;
    const Footer* m_lowerTop = nullptr;
    const Footer* m_upperTop = nullptr;
};

//------------------------------------------------------------------------------
// DoubleEndedStackAllocator::View
//   片方の端を Allocator concept に合わせて見せる。AllocatorAdapter に渡せば IAllocator にもなる。
//------------------------------------------------------------------------------

class DoubleEndedStackAllocator::View
{
public:
    View(DoubleEndedStackAllocator& allocator, StackEnd end) noexcept : m_allocator(&allocator), m_end(end) {}

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_allocator->Allocate(m_end, size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        m_allocator->Deallocate(m_end, ptr);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_allocator->Owns(m_end, ptr);
    }

    void Reset() noexcept
    {
        m_allocator->Reset(m_end);
    }

    [[nodiscard]] StackEnd End() const noexcept
    {
        return m_end;
    }

private:
    DoubleEndedStackAllocator* m_allocator;
    StackEnd m_end;
};

inline DoubleEndedStackAllocator::View DoubleEndedStackAllocator::GetView(StackEnd end) noexcept
{
    return View(*this, end);
}

//------------------------------------------------------------------------------
// DoubleEndedStackScope
//   片方のスタックのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//------------------------------------------------------------------------------

class DoubleEndedStackScope
{
public:
    DoubleEndedStackScope(DoubleEndedStackAllocator& allocator, StackEnd end) noexcept
        : m_allocator(allocator), m_end(end), m_marker(allocator.GetMarker(end))
    {
    }

    ~DoubleEndedStackScope()
    {
        m_allocator.RewindTo(m_end, m_marker);
    }

    DoubleEndedStackScope(const DoubleEndedStackScope&) = delete;
    DoubleEndedStackScope& operator=(const DoubleEndedStackScope&) = delete;

private:
    DoubleEndedStackAllocator& m_allocator;
    StackEnd m_end;
    DoubleEndedStackAllocator::Marker m_marker;
};

} // namespace gmem
```


**`Allocators/src/DoubleEndedStackAllocator.cpp`**（新規）

```cpp
#include "gmem/DoubleEndedStackAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

DoubleEndedStackAllocator::DoubleEndedStackAllocator(void* buffer, std::size_t size) noexcept
    : m_begin(static_cast<std::byte*>(buffer)), m_capacity(size), m_upper(size)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
}

DoubleEndedStackAllocator::DoubleEndedStackAllocator(ArenaRegion& region) noexcept
    : DoubleEndedStackAllocator(region.Base(), region.Size())
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "DoubleEndedStackAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

DoubleEndedStackAllocator::DoubleEndedStackAllocator(DoubleEndedStackAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_lower(std::exchange(other.m_lower, 0)),
      m_upper(std::exchange(other.m_upper, 0)),
      m_peak(std::exchange(other.m_peak, 0)),
      m_lowerTop(std::exchange(other.m_lowerTop, nullptr)),
      m_upperTop(std::exchange(other.m_upperTop, nullptr))
{
}

DoubleEndedStackAllocator& DoubleEndedStackAllocator::operator=(DoubleEndedStackAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_lower = std::exchange(other.m_lower, 0);
        m_upper = std::exchange(other.m_upper, 0);
        m_peak = std::exchange(other.m_peak, 0);
        m_lowerTop = std::exchange(other.m_lowerTop, nullptr);
        m_upperTop = std::exchange(other.m_upperTop, nullptr);
    }
    return *this;
}

void DoubleEndedStackAllocator::Deallocate(StackEnd end, void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }

    const Footer*& top = end == StackEnd::Lower ? m_lowerTop : m_upperTop;
    if (top == nullptr || top->block != ptr) [[unlikely]]
    {
        GMEM_ASSERT(false, "DoubleEndedStackAllocator は、同じ端で確保と逆の順番（LIFO）でしか解放できません");
        return;
    }

    // 巻き戻すとフッタも解放されるので、先に読み出しておく
    const Footer footer = *top;
    RewindTo(end, Marker{footer.before, footer.previous});
}

void DoubleEndedStackAllocator::RewindTo(StackEnd end, const Marker& marker) noexcept
{
    if (end == StackEnd::Lower)
    {
        GMEM_ASSERT(marker.offset <= m_lower, "マーカーが現在の位置より先にあります");
        DebugFill(m_begin + marker.offset, m_lower - marker.offset, kFreedFill);
        m_lower = marker.offset;
        m_lowerTop = marker.top;
    }
    else
    {
        GMEM_ASSERT(marker.offset >= m_upper && marker.offset <= m_capacity, "マーカーが現在の位置より先にあります");
        DebugFill(m_begin + m_upper, marker.offset - m_upper, kFreedFill);
        m_upper = marker.offset;
        m_upperTop = marker.top;
    }
}

} // namespace gmem
```


### 状態

| メンバ | 意味 |
|---|---|
| `m_lower` | 下のスタックの終わり。先頭から `m_lower` バイトが下のスタック |
| `m_upper` | 上のスタックの始まり。`m_upper` から末尾までが上のスタック |
| `m_lowerTop` / `m_upperTop` | それぞれのスタックの一番上のフッタ |

常に `m_lower <= m_upper` が成り立ち、`m_upper - m_lower` が空き領域の大きさです。空のときは `m_lower = 0`、`m_upper = m_capacity` です。

### `BumpUp` と `BumpDown`

切り出しの計算は、2つの小さな関数にまとめました。

`BumpUp` は第7章のリニアアロケータの `Allocate` と同じ計算です。詰め物を足してアライメントをそろえ、上限（下のスタックにとっては `m_upper`）を超えないかを引き算で確かめます。

`BumpDown` は、その逆向きです。

1. 現在の位置から `size` を引いた位置を候補にする
2. 候補のアドレスを、アライメントの倍数に**切り下げる**。切り下げる量（詰め物）は、アドレスの下位ビット `address & (alignment - 1)` そのもの
3. 切り下げた位置が下限（`m_lower`）を下回らないかを確かめる

```text
上のスタックで 8 バイトを 16 バイト境界に確保する（現在の位置 = 0x1005）

   0x0FF0          0x0FFD     0x1005
     ↓               ↓          ↓
     [ブロック 8 バイト |詰め物 |  使用中...
     ↑                  ↑
  切り下げた位置      候補 = 0x1005 - 8 = 0x0FFD
  （0x0FFD & ~15 = 0x0FF0、詰め物は 0x0FFD & 15 = 13 バイト）
```

上へ伸びる場合は、詰め物は**ブロックの前**（低いアドレス側）に入りますが、下へ伸びる場合は**ブロックの後ろ**（高いアドレス側）に入ります。どちらも、上限や下限との比較を引き算で行い、オーバーフローを防いでいます。

### フッタの位置

フッタは、スタックが伸びる方向の「先」に置きます。

```text
下のスタック: [詰め物|ブロック|フッタ]→ 伸びる方向
上のスタック: 伸びる方向 ←[フッタ|ブロック|詰め物]
```

どちらのスタックでも、一番上のフッタは「空き領域との境目」にあります。フッタには、第8章と同じく、確保する前の位置（`before`）、1つ前のフッタ（`previous`）、ブロックの先頭（`block`）を記録します。

### 確保の手順

`AllocateLower` と `AllocateUpper` は、ブロックとフッタを**両方とも切り出せることを確かめてから**、状態を書き換えます。

```cpp
std::size_t offset = m_lower; // 作業用のコピー
if (!BumpUp(offset, size, ...) || !BumpUp(offset, sizeof(Footer), ...))
{
    return nullptr; // m_lower はまだ書き換えていない
}
// ここから状態を書き換える
```

第8章では、フッタが入らなかったときに `RewindTo` でブロックの確保を取り消していました。本章では、位置のコピーで計算を進め、すべて成功したときだけ本物の位置に書き戻します。取り消しの処理が要らないので、より単純で、失敗したときに状態が変わらないことも明らかです。

### 解放と巻き戻し

`Deallocate(end, ptr)` は、指定した端のスタックの一番上のブロックかを確かめてから、フッタの `before` まで巻き戻します。第8章と同じく、違反した解放はアサートに失敗し、Release では無視します。

`Deallocate` に端を指定させているのは、どちらのスタックのブロックかをアロケータが調べなくて済むようにするためです。調べること自体は `Owns(end, ptr)` でできますが、利用者は普通、どちらの端から確保したかを知っています。端を間違えた場合も、その端の一番上のブロックと一致しないので、アサートで検出できます。

`RewindTo` は、端によって巻き戻す向きが逆になります。下のスタックはオフセットを**小さく**、上のスタックはオフセットを**大きく**して巻き戻します。

### OnDemand の領域は使えない

[第5章](chapter05.md)の `OnDemand` の領域は、「先頭から何バイトまでコミット済みか」で状態を表すので、末尾から使い始める上のスタックとは相性がよくありません。そこで、領域を受け取るコンストラクタでは、領域の全体がコミット済み（`Upfront`）であることをアサートで確かめています。

両端からコミットできるように `ArenaRegion` を拡張することもできますが、ダブルエンドスタックを使う場面（レベルのロードなど）では、領域の大きさが予算そのものなので、最初に全体をコミットしても困ることはほとんどありません。

## 9.3 `View`：片方の端を普通のアロケータとして使う

ダブルエンドスタックの `Allocate` と `Deallocate` は、端を指定する引数を持つので、[第4章](chapter04.md)の `Allocator` concept を満たしません。そのままでは、共通テストも、`IAllocator` を受け取るコードも使えません。

そこで、片方の端を固定して、普通のアロケータとして見せる `View` クラスを用意しました（ヘッダの後半）。`View` はアロケータへのポインタと端を持つだけの小さなクラスで、`Allocate(size, alignment)`、`Deallocate(ptr)`、`Owns`、`Reset` を、端を補って転送します。

```cpp
gmem::DoubleEndedStackAllocator level(*region);
auto persistent = level.GetView(gmem::StackEnd::Lower);
auto temporary = level.GetView(gmem::StackEnd::Upper);

gmem::AllocatorAdapter adapter(temporary, "LoadTemporary");
loader.SetScratchAllocator(adapter); // IAllocator& を受け取る関数に、一時データ用の端だけを渡す
```

ロード処理には一時データ用の端だけを渡し、永続データ用の端は別のコードが使う、という分け方ができます。このように、1つのオブジェクトを別のインターフェースで見せるクラスは、一般に**ビュー**や**アダプタ**と呼ばれます。`View` はアロケータを所有しないので、アロケータより長く使ってはいけません。また、アロケータをムーブすると、ムーブ元から作った `View` は使えなくなります。

`DoubleEndedStackScope` は、片方の端だけを巻き戻す RAII クラスです。もう片方の端の確保には影響しません。

## 9.4 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -36,23 +36,25 @@
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
+    <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
+    <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -40,12 +40,13 @@
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
+    <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
```


### テストコード

**`Tests/DoubleEndedStackAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/DoubleEndedStackAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <utility>

using namespace gmem::literals;
using gmem::StackEnd;

using View = gmem::DoubleEndedStackAllocator::View;
static_assert(gmem::Allocator<View>);
static_assert(gmem::OwningAllocator<View>);
static_assert(gmem::ResettableAllocator<View>);

//------------------------------------------------------------------------------
// 共通テスト：下の端と上の端を、それぞれ普通のアロケータとしてテストする
//------------------------------------------------------------------------------

namespace {

template <StackEnd End>
struct DoubleEndedEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    DoubleEndedEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "DoubleEnded", .size = kCapacity});
        allocator = gmem::DoubleEndedStackAllocator(*region);
    }

    View& Get()
    {
        return view;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DoubleEndedStackAllocator allocator;
    View view{allocator, End};
};

using DoubleEndedEnvs = ::testing::Types<DoubleEndedEnv<StackEnd::Lower>, DoubleEndedEnv<StackEnd::Upper>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(DoubleEnded, AllocatorConformanceTest, DoubleEndedEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// ダブルエンドスタック固有のテスト
//------------------------------------------------------------------------------

namespace {

class DoubleEndedStackTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::DoubleEndedStackAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(DoubleEndedStackTest, StacksGrowTowardEachOther)
{
    auto* lower1 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Lower, 16));
    auto* lower2 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Lower, 16));
    auto* upper1 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 16));
    auto* upper2 = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 16));

    EXPECT_EQ(lower1, m_buffer);                      // 下は先頭から
    EXPECT_GT(lower2, lower1);                        // 上へ伸びる
    EXPECT_EQ(upper1, m_buffer + sizeof(m_buffer) - 16); // 上は末尾から
    EXPECT_LT(upper2, upper1);                        // 下へ伸びる
    EXPECT_LT(lower2, upper2);
}

TEST_F(DoubleEndedStackTest, UsageIsTrackedPerEnd)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 16), nullptr);
    ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 32), nullptr);

    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 16u + gmem::DoubleEndedStackAllocator::kFooterSize);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 32u + gmem::DoubleEndedStackAllocator::kFooterSize);
    EXPECT_EQ(m_allocator.Remaining(),
              sizeof(m_buffer) - m_allocator.Used(StackEnd::Lower) - m_allocator.Used(StackEnd::Upper));
}

TEST_F(DoubleEndedStackTest, UpperAllocationsAreAligned)
{
    for (std::size_t alignment = 1; alignment <= 128; alignment *= 2)
    {
        void* p = m_allocator.Allocate(StackEnd::Upper, 5, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment)) << alignment;
    }
}

TEST_F(DoubleEndedStackTest, FreeSpaceIsSharedByBothEnds)
{
    // 片方だけで、ほぼ全体を使える
    void* big = m_allocator.Allocate(StackEnd::Upper, 900, 8);
    ASSERT_NE(big, nullptr);
    m_allocator.Deallocate(StackEnd::Upper, big);
    EXPECT_NE(m_allocator.Allocate(StackEnd::Lower, 900, 8), nullptr);
}

TEST_F(DoubleEndedStackTest, CollisionFailsWithoutChangingState)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 500, 8), nullptr);
    ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 400, 8), nullptr);
    const auto lowerUsed = m_allocator.Used(StackEnd::Lower);
    const auto upperUsed = m_allocator.Used(StackEnd::Upper);

    // 下は 528 バイト（ブロック 500 + 詰め物 4 + フッタ 24）、上は 424 バイト使っているので、残りは 72 バイト。
    // ブロックとフッタが入らなければ失敗する
    EXPECT_EQ(m_allocator.Allocate(StackEnd::Lower, 60, 8), nullptr);
    EXPECT_EQ(m_allocator.Allocate(StackEnd::Upper, 60, 8), nullptr);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), lowerUsed);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), upperUsed);

    // 入る大きさなら、どちらからでも確保できる
    EXPECT_NE(m_allocator.Allocate(StackEnd::Upper, 40, 8), nullptr);
}

TEST_F(DoubleEndedStackTest, EachEndIsIndependentLifo)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    // 確保した全体の順番では lower が先だが、端ごとに LIFO なので lower を先に解放してよい
    m_allocator.Deallocate(StackEnd::Lower, lower);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 0u);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));

    m_allocator.Deallocate(StackEnd::Upper, upper);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
}

TEST_F(DoubleEndedStackTest, OwnsDistinguishesEnds)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    EXPECT_TRUE(m_allocator.Owns(StackEnd::Lower, lower));
    EXPECT_FALSE(m_allocator.Owns(StackEnd::Upper, lower));
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));
    EXPECT_FALSE(m_allocator.Owns(StackEnd::Lower, upper));
    EXPECT_TRUE(m_allocator.Owns(lower));
    EXPECT_TRUE(m_allocator.Owns(upper));
    EXPECT_FALSE(m_allocator.Owns(m_buffer + 512)); // 間の空き
}

TEST_F(DoubleEndedStackTest, WrongEndDeallocateAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);
    const auto used = m_allocator.Used(StackEnd::Upper);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(StackEnd::Lower, upper); // 上のブロックを下で解放しようとした
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), used);
}

TEST(DoubleEndedStackDeathTest, NonLifoDeallocateAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[512];
    gmem::DoubleEndedStackAllocator allocator(buffer, sizeof(buffer));
    void* a = allocator.Allocate(StackEnd::Upper, 16);
    ASSERT_NE(allocator.Allocate(StackEnd::Upper, 16), nullptr);

    EXPECT_DEATH(allocator.Deallocate(StackEnd::Upper, a), "LIFO");
}

TEST_F(DoubleEndedStackTest, ResetOneEndKeepsTheOther)
{
    ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 64), nullptr);
    void* upper = m_allocator.Allocate(StackEnd::Upper, 64);

    m_allocator.Reset(StackEnd::Lower);
    EXPECT_EQ(m_allocator.Used(StackEnd::Lower), 0u);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, upper));

    m_allocator.ResetAll();
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
    EXPECT_EQ(m_allocator.Remaining(), sizeof(m_buffer));
}

TEST_F(DoubleEndedStackTest, ScopeRewindsOnlyItsEnd)
{
    void* lower = m_allocator.Allocate(StackEnd::Lower, 64);
    const auto lowerUsed = m_allocator.Used(StackEnd::Lower);
    {
        gmem::DoubleEndedStackScope temporary(m_allocator, StackEnd::Upper);
        ASSERT_NE(m_allocator.Allocate(StackEnd::Upper, 200), nullptr);
        ASSERT_NE(m_allocator.Allocate(StackEnd::Lower, 32), nullptr); // 下は巻き戻されない
    }
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
    EXPECT_GT(m_allocator.Used(StackEnd::Lower), lowerUsed);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Lower, lower));
}

TEST_F(DoubleEndedStackTest, PeakUsedCountsBothEnds)
{
    void* a = m_allocator.Allocate(StackEnd::Lower, 100, 8);
    void* b = m_allocator.Allocate(StackEnd::Upper, 200, 8);
    const auto peak = m_allocator.Used(StackEnd::Lower) + m_allocator.Used(StackEnd::Upper);
    m_allocator.Deallocate(StackEnd::Upper, b);
    m_allocator.Deallocate(StackEnd::Lower, a);

    EXPECT_EQ(m_allocator.PeakUsed(), peak);
}

TEST_F(DoubleEndedStackTest, DebugFillOnUpperDeallocate)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 32));
    EXPECT_EQ(p[0], gmem::kAllocatedFill);
    m_allocator.Deallocate(StackEnd::Upper, p);
    EXPECT_EQ(p[0], gmem::kFreedFill);
    EXPECT_EQ(p[31], gmem::kFreedFill);
#endif
}

TEST_F(DoubleEndedStackTest, ViewWorksThroughIAllocator)
{
    View upper = m_allocator.GetView(StackEnd::Upper);
    gmem::AllocatorAdapter adapter(upper, "Temporary");
    gmem::IAllocator& allocator = adapter;

    void* p = allocator.Allocate(64);
    EXPECT_TRUE(m_allocator.Owns(StackEnd::Upper, p));
    allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.Used(StackEnd::Upper), 0u);
}

TEST(DoubleEndedStackRegionDeathTest, OnDemandRegionIsRejected)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 1_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Lazy", .size = 256_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});

    EXPECT_DEATH(gmem::DoubleEndedStackAllocator allocator(*region), "CommittedSize");
}

//------------------------------------------------------------------------------
// ゲームでの使い方：永続データを下に、ロード中の一時データを上に積む
//------------------------------------------------------------------------------

TEST(DoubleEndedStackUsageTest, LevelLoadWithTemporaryData)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 16_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Level", .size = 4_MiB});
    gmem::DoubleEndedStackAllocator level(*region);

    for (int asset = 0; asset < 8; ++asset)
    {
        // 一時データ（ファイルの中身）を上に確保し、それを解析した結果を下に残す
        gmem::DoubleEndedStackScope fileScope(level, StackEnd::Upper);
        void* file = level.Allocate(StackEnd::Upper, 256_KiB);
        ASSERT_NE(file, nullptr);
        void* parsed = level.Allocate(StackEnd::Lower, 64_KiB);
        ASSERT_NE(parsed, nullptr);
    } // ファイルの中身は、アセットごとに捨てられる

    EXPECT_EQ(level.Used(StackEnd::Upper), 0u);
    // 永続データは 8 × 64KB だけ。一時データの領域は使い回された
    EXPECT_LT(level.Used(StackEnd::Lower), 8 * 64_KiB + 8 * 64);
    EXPECT_LT(level.PeakUsed(), 8 * 64_KiB + 256_KiB + 1_KiB);
}
```


共通テストは、`View` を使って、下の端と上の端のそれぞれに対して実行します。環境クラスでは、`View` をメンバとして持ち、`Get()` でその参照を返しています。`view` の初期化に `allocator` を使っているので、メンバの宣言の順番（`allocator` が先）が大切です。

上の端の共通テストで、`ReturnsAlignedWritableMemory` は `BumpDown` のアライメントの計算を、1 〜 4096 のすべてのアライメントで確かめてくれます。下へ伸びる計算は間違えやすいので、共通テストがあることの価値が大きい部分です。

固有のテストでは、次のことを確かめます。

| テスト | 確かめること |
|---|---|
| `StacksGrowTowardEachOther` | 下は先頭から上へ、上は末尾から下へ伸びる |
| `FreeSpaceIsSharedByBothEnds` | 片方の端だけで、ほぼ全体を使える |
| `CollisionFailsWithoutChangingState` | 2つのスタックがぶつかると失敗し、どちらの状態も変わらない |
| `EachEndIsIndependentLifo` | 端ごとに LIFO なので、全体の確保の順番とは関係なく解放できる |
| `WrongEndDeallocateAsserts` | 上のブロックを下の端で解放しようとすると、アサートに失敗する |
| `ScopeRewindsOnlyItsEnd` | スコープは片方の端だけを巻き戻す |
| `OnDemandRegionIsRejected` | `OnDemand` の領域を渡すとアサートに失敗する（Death Test） |
| `LevelLoadWithTemporaryData` | 本章の冒頭のロードの例。一時データの領域が使い回される |

`CollisionFailsWithoutChangingState` では、コメントに使用量の計算を書いています。下の端は「ブロック 500 バイト + フッタのアライメントのための詰め物 4 バイト + フッタ 24 バイト」で 528 バイトです。境界のテストでは、このように期待値の根拠をコメントに残しておくと、後でテストが失敗したときに、テストとコードのどちらが間違っているのかを判断しやすくなります。

## 9.5 ベンチマーク

**`Benchmarks/DoubleEndedStackAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/DoubleEndedStackAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace gmem::literals;
using gmem::StackEnd;

namespace {

// 片方の端を、共通ベンチマークのアロケータとして見せる環境
template <StackEnd End>
struct DoubleEndedEnv
{
    DoubleEndedEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "DoubleEnded", .size = 64_MiB, .prefault = true});
        allocator = gmem::DoubleEndedStackAllocator(*region);
    }

    gmem::DoubleEndedStackAllocator::View& Get()
    {
        return view;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DoubleEndedStackAllocator allocator;
    gmem::DoubleEndedStackAllocator::View view{allocator, End};
};

using LowerEnv = DoubleEndedEnv<StackEnd::Lower>;
using UpperEnv = DoubleEndedEnv<StackEnd::Upper>;

//------------------------------------------------------------------------------
// アセットのロード：ファイルの中身（一時データ）を読み込み、解析した結果（永続データ）だけを残す。
// 一時データと永続データの確保が交互に起きるので、1つのスタックでは LIFO にならない。
//------------------------------------------------------------------------------

constexpr int kAssetCount = 256;

struct AssetSizes
{
    std::vector<std::uint32_t> file;   // ファイルの大きさ（4KB 〜 256KB）
    std::vector<std::uint32_t> parsed; // 解析後の大きさ（ファイルの 1/4 程度）
};

const AssetSizes& GetAssetSizes()
{
    static const AssetSizes sizes = [] {
        AssetSizes result;
        std::mt19937 rng(11);
        std::uniform_int_distribution<std::uint32_t> fileSize(4 * 1024, 256 * 1024);
        for (int i = 0; i < kAssetCount; ++i)
        {
            result.file.push_back(fileSize(rng));
            result.parsed.push_back(result.file.back() / 4);
        }
        return result;
    }();
    return sizes;
}

// malloc / free で同じことをする
void BM_LoadAssets_Malloc(benchmark::State& state)
{
    const AssetSizes& sizes = GetAssetSizes();
    std::vector<void*> persistent(kAssetCount);

    for (auto _ : state)
    {
        for (int i = 0; i < kAssetCount; ++i)
        {
            void* file = std::malloc(sizes.file[i]);
            std::memset(file, i, 64); // ファイルを読んだことにする
            persistent[i] = std::malloc(sizes.parsed[i]);
            std::memcpy(persistent[i], file, 64); // 解析したことにする
            std::free(file);
        }
        benchmark::ClobberMemory();
        for (void* p : persistent) // レベルのアンロード
        {
            std::free(p);
        }
    }
    state.SetItemsProcessed(state.iterations() * kAssetCount);
}
BENCHMARK(BM_LoadAssets_Malloc)->Unit(benchmark::kMicrosecond);

// ダブルエンドスタック：一時データを上に、永続データを下に積む
void BM_LoadAssets_DoubleEnded(benchmark::State& state)
{
    const AssetSizes& sizes = GetAssetSizes();
    LowerEnv env; // 下の端の環境を作り、両端を直接使う
    gmem::DoubleEndedStackAllocator& level = env.allocator;

    for (auto _ : state)
    {
        for (int i = 0; i < kAssetCount; ++i)
        {
            void* file = level.Allocate(StackEnd::Upper, sizes.file[i]);
            std::memset(file, i, 64);
            void* parsed = level.Allocate(StackEnd::Lower, sizes.parsed[i]);
            std::memcpy(parsed, file, 64);
            level.Deallocate(StackEnd::Upper, file);
        }
        benchmark::ClobberMemory();
        level.Reset(StackEnd::Lower); // レベルのアンロード
    }
    state.SetItemsProcessed(state.iterations() * kAssetCount);
    state.counters["PeakKiB"] = static_cast<double>(level.PeakUsed()) / 1024.0;
}
BENCHMARK(BM_LoadAssets_DoubleEnded)->Unit(benchmark::kMicrosecond);

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_LIFO;

// それぞれの端は LIFO のスタックなので、LIFO の共通ベンチマークだけを登録する
BENCHMARK_TEMPLATE(BM_AllocDealloc, LowerEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_AllocDealloc, UpperEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, LowerEnv)->Arg(1000);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, UpperEnv)->Arg(1000);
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
+    <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
   </ItemGroup>
```


共通ベンチマークのうち、LIFO の順番で解放する `BM_AllocDealloc` と `BM_Batch_LIFO` を、それぞれの端で測ります。

さらに、本章の冒頭の例を `BM_LoadAssets` として測ります。256 個のアセットについて、4KB 〜 256KB のファイルの中身（一時データ）を確保し、その 1/4 の大きさの解析結果（永続データ）を確保してから、一時データを解放します。最後に永続データをすべて解放します（レベルのアンロード）。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="LoadAssets|<LowerEnv>|<UpperEnv>|BM_AllocDealloc<StackEnv>/64|Batch_LIFO<StackEnv>" --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

| ベンチマーク | 中央値（経過時間） |
|---|---|
| `BM_AllocDealloc<LowerEnv>/64` | 3.52 ns |
| `BM_AllocDealloc<UpperEnv>/64` | 5.06 ns |
| `BM_AllocDealloc<StackEnv>/64`（第8章） | 3.46 ns |
| `BM_Batch_LIFO<LowerEnv>/1000` | 4.47 µs |
| `BM_Batch_LIFO<UpperEnv>/1000` | 4.29 µs |
| `BM_Batch_LIFO<StackEnv>/1000`（第8章） | 4.38 µs |
| `BM_LoadAssets_Malloc` | 112 µs |
| `BM_LoadAssets_DoubleEnded` | 1.89 µs（ピーク使用量 8,572 KiB） |

**それぞれの端の速さは、第8章のスタックアロケータとほぼ同じ。** 上の端の `BM_AllocDealloc` が少し遅いのは、`BumpDown` の計算がやや多いためと考えられます。

**同じベンチマークでも、実行のたびに値が変わる。** 第8章で `BM_AllocDealloc<StackEnv>/64` を測ったときは 8.65ns でしたが、今回は 3.46ns でした。同じコードでも、CPU のクロックや他のプロセスの状態によって、実行ごとに2倍程度の差が出ることがあります。[第6章](chapter06.md)で述べたとおり、比べたいものは**同じ実行の中で並べて**測り、別の日に測った値どうしを比べないようにしましょう。本章の表の値は、すべて同じ実行の中で測ったものです。

**アセットのロードは約 59 倍速い。** `malloc` では、1回あたり 4KB 〜 256KB の大きな確保と解放を繰り返すため、1アセットあたり約 440ns かかっています。ダブルエンドスタックでは約 7ns です。ピーク使用量は約 8.4MB でした。永続データ（ファイルの 1/4）の合計に、読み込み中のファイル 1 つ分（256KB 以下）を足した程度です。レベルの全ファイル（約 33MB）を同時に持つ必要はありません。一時データの領域が、アセットごとに使い回されていることが分かります。

## 9.6 使いどころ

### 向いている場面

| 場面 | 下の端 | 上の端 |
|---|---|---|
| **レベルのロード** | レベルの永続データ | ファイルの読み込みバッファ、解析の作業領域 |
| **起動時の初期化** | エンジンの永続データ | 初期化中だけ使う一時データ |
| **ゲーム機の1つのメモリプール** | 長寿命のデータ | 短寿命のデータ |

共通するのは、「寿命が2種類あり、それぞれの中では LIFO で済むが、2種類が交互に確保される」という状況です。

### 向いていない場面

- **3種類以上の寿命**：端は2つしかありません。寿命の種類が増えたら、[第5章](chapter05.md)のアリーナで領域を分けます
- **それぞれの最大量が分かっている場合**：2つのスタックアロケータに別々の領域を与えるほうが、ぶつかったときにどちらが原因かがはっきりします。ダブルエンドスタックでは、片方が使いすぎると**もう片方の確保が失敗する**ので、予算超過の犯人が分かりにくくなります。デバッグのために、それぞれの端の使用量（`Used`）とピークを記録しておきましょう
- **解放の順番が決まらないデータ**：第8章と同じく、プールや TLSF を使います

## まとめ

- ダブルエンドスタックアロケータは、1つのメモリの両端から2つのスタックを伸ばす。2つのスタックは空き領域を共有する
- 下へ伸びるスタックでは、アドレスをアライメントの倍数に切り下げる。詰め物は `address & (alignment - 1)` で求まる
- ブロックとフッタを両方とも切り出せることを確かめてから、状態を書き換える。失敗しても状態が変わらない
- 片方の端を普通のアロケータとして見せる `View` を作り、共通テストや `IAllocator` で使えるようにした
- 一時データと永続データが交互に確保されるアセットのロードで、`malloc` より約 59 倍速く、一時データの領域を使い回せた
- ベンチマークの値は実行ごとに変わる。比べるものは同じ実行の中で測る
