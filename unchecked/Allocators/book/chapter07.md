# 第7章 リニアアロケータ（バンプアロケータ）

[← 前章：テストとベンチマークの基盤づくり](chapter06.md) ｜ [目次へ戻る](README.md) ｜ [次章：スタックアロケータ →](chapter08.md)

第2部の最初は、最も単純で最も速いアロケータ、**リニアアロケータ**です。ポインタを進めるだけでメモリを切り出すことから、**バンプアロケータ**（bump allocator）とも呼ばれます。

単純だからといって、おもちゃではありません。リニアアロケータは、実際のゲームエンジンで最もよく使われるアロケータの1つです。ロード時のデータ、フレームごとの一時データ、関数の中の作業領域など、[第1章](chapter01.md)で分類した寿命のうち「まとめて捨てられる」メモリのほとんどは、リニアアロケータで扱えます。本章の最後のベンチマークでは、`malloc` の10倍から50倍の速さが出ます。

## 7.1 原理：ポインタを進めるだけの最速アロケータ

リニアアロケータは、連続したメモリ（バッファ）と、「次に切り出す位置」を表すオフセットを1つだけ持ちます。

```text
確保前:   [                     空き                         ]
           ↑offset = 0

A(16)を確保: [AAAA|                空き                         ]
                  ↑offset = 16

B(32)を確保: [AAAA|BBBBBBBB|         空き                         ]
                           ↑offset = 48

Reset:     [                     空き                         ]
           ↑offset = 0
```

- **確保**：オフセットをアライメントに合わせて切り上げ、要求された大きさだけ進める。計算は足し算と比較だけ
- **解放**：個別の解放はできない。`Reset` でオフセットを 0 に戻すと、確保したメモリがすべて一度に解放される
- **断片化**：起きない。空き領域は常に「オフセットより後ろ」の1つだけ

個別に解放できないことが、そのまま速さの理由です。どのブロックが使用中かを管理する必要がないので、空きブロックのリストも、ブロックのヘッダも要りません。管理情報はオフセット1つだけです。

## 7.2 デバッグ用の埋め尽くし

実装の前に、デバッグ用の小さな部品を作ります。

リニアアロケータで起きやすいバグは、**`Reset` した後に、古いポインタを使い続ける**ことです。`Reset` の後もメモリそのものは残っているので、古いデータを読めてしまいます。次の確保で上書きされるまでは正しく動いているように見えるため、発見が遅れます。

そこで Debug 構成では、確保したメモリを `0xCD`、解放したメモリを `0xDD` で埋めることにします。解放済みのメモリを読むと `0xDDDDDDDD` のような値が出てくるので、デバッガで見ればすぐに「解放済みのメモリを読んでいる」と分かります。この値は、MSVC のデバッグ版 CRT のヒープが使う値と同じです。Visual Studio を使い慣れた人なら、見覚えがあるはずです。

まず、機能のスイッチを `Config.h` に追加します。

**`Allocators/include/gmem/Config.h`**（変更）

```diff
@@ -46,12 +46,17 @@
 
 // アサート：Debug と Profile で有効
 #if !defined(GMEM_ENABLE_ASSERTS)
 #define GMEM_ENABLE_ASSERTS (GMEM_CONFIG_DEBUG || GMEM_CONFIG_PROFILE)
 #endif
 
+// デバッグ用の埋め尽くし：確保したメモリと解放したメモリを決まった値で埋める。Debug だけで有効
+#if !defined(GMEM_ENABLE_DEBUG_FILL)
+#define GMEM_ENABLE_DEBUG_FILL GMEM_CONFIG_DEBUG
+#endif
+
 //------------------------------------------------------------------------------
 // コンパイラ固有の機能
 //------------------------------------------------------------------------------
 
 #define GMEM_FORCEINLINE __forceinline
 #define GMEM_NOINLINE __declspec(noinline)
```


埋め尽くしの関数です。

**`Allocators/include/gmem/DebugFill.h`**（新規）

```cpp
#pragma once

#include "gmem/Config.h"

#include <cstddef>
#include <cstring>

namespace gmem {

// 確保した直後のメモリを埋める値。初期化を忘れた変数を見つけやすくする
inline constexpr std::byte kAllocatedFill{0xCD};

// 解放したメモリを埋める値。解放済みのメモリを使い続けるバグを見つけやすくする
inline constexpr std::byte kFreedFill{0xDD};

// GMEM_ENABLE_DEBUG_FILL が有効なときだけ、[ptr, ptr + size) を value で埋める。
// 無効なときは何もしない（呼び出しごと最適化で消える）。
inline void DebugFill([[maybe_unused]] void* ptr, [[maybe_unused]] std::size_t size,
                      [[maybe_unused]] std::byte value) noexcept
{
#if GMEM_ENABLE_DEBUG_FILL
    std::memset(ptr, static_cast<int>(value), size);
#endif
}

} // namespace gmem
```


スイッチが無効なときは関数の中身が空になり、インライン展開で呼び出しごと消えます。Release 構成でのコストはゼロです。

## 7.3 実装：`Allocate` / `Reset`

**`Allocators/include/gmem/LinearAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// LinearAllocator（バンプアロケータ）
//   先頭から順にメモリを切り出していくだけのアロケータ。
//   - 確保：オフセットを進めるだけ。O(1) で、本書のアロケータの中で最も速い
//   - 解放：個別の解放はできない。Reset で全部を、RewindTo でマーカー以降をまとめて解放する
//   - 断片化：起きない
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class LinearAllocator
{
public:
    // 確保の位置を表す値。GetMarker で取得し、RewindTo で巻き戻す
    using Marker = std::size_t;

    // 何も管理していない空のアロケータ。Allocate は常に nullptr を返す
    LinearAllocator() noexcept = default;

    // 任意のバッファを管理する。バッファはアロケータより長く生きること
    LinearAllocator(void* buffer, std::size_t size) noexcept;

    // アリーナの領域を管理する。OnDemand の領域なら、使った分だけコミットする
    explicit LinearAllocator(ArenaRegion& region) noexcept;

    LinearAllocator(LinearAllocator&& other) noexcept;
    LinearAllocator& operator=(LinearAllocator&& other) noexcept;
    LinearAllocator(const LinearAllocator&) = delete;
    LinearAllocator& operator=(const LinearAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");

        // 足し算があふれないように、引き算で残りと比べる
        const std::size_t padding = AlignmentPadding(m_begin + m_offset, alignment);
        const std::size_t remaining = m_capacity - m_offset;
        if (padding > remaining || size > remaining - padding) [[unlikely]]
        {
            return nullptr;
        }

        const std::size_t newOffset = m_offset + padding + size;
        if (newOffset > m_committed) [[unlikely]]
        {
            if (!CommitUpTo(newOffset))
            {
                return nullptr;
            }
        }

        std::byte* ptr = m_begin + m_offset + padding;
        m_offset = newOffset;
        if (m_offset > m_peak)
        {
            m_peak = m_offset;
        }
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    // 個別の解放はできないので何もしない。他のアロケータのポインタを渡すとアサートに失敗する
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保したメモリではありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, m_offset);
    }

    // 確保したメモリをすべて解放する。コミットしたメモリはそのまま残す
    void Reset() noexcept
    {
        RewindTo(0);
    }

    [[nodiscard]] Marker GetMarker() const noexcept
    {
        return m_offset;
    }

    // marker を取得した後に確保したメモリを、まとめて解放する
    void RewindTo(Marker marker) noexcept
    {
        GMEM_ASSERT(marker <= m_offset, "マーカーが現在の位置より先にあります");
        DebugFill(m_begin + marker, m_offset - marker, kFreedFill);
        m_offset = marker;
    }

    // 領域を管理している場合、使っていない部分のコミットを解除して物理メモリを返す
    void TrimCommitted() noexcept;

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // 使用中のバイト数（アライメントの詰め物を含む）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return m_offset;
    }

    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_capacity - m_offset;
    }

    // これまでで最も多く使ったときのバイト数。予算を決めるときの目安になる
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_peak;
    }

private:
    // [m_begin, m_begin + offset) がコミット済みになるようにする（遅い経路）
    GMEM_NOINLINE bool CommitUpTo(std::size_t offset) noexcept;

    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_offset = 0;    // 次に切り出す位置（先頭からのバイト数）
    std::size_t m_committed = 0; // 先頭からコミット済みのバイト数
    std::size_t m_peak = 0;
    ArenaRegion* m_region = nullptr; // 領域を管理しているときだけ設定する
};

//------------------------------------------------------------------------------
// LinearScope
//   作ったときのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//   関数の中の一時的な作業領域に使う。
//------------------------------------------------------------------------------

class LinearScope
{
public:
    explicit LinearScope(LinearAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    ~LinearScope()
    {
        m_allocator.RewindTo(m_marker);
    }

    LinearScope(const LinearScope&) = delete;
    LinearScope& operator=(const LinearScope&) = delete;

private:
    LinearAllocator& m_allocator;
    LinearAllocator::Marker m_marker;
};

} // namespace gmem
```


**`Allocators/src/LinearAllocator.cpp`**（新規）

```cpp
#include "gmem/LinearAllocator.h"

#include "gmem/MemoryArena.h"

#include <utility>

namespace gmem {

LinearAllocator::LinearAllocator(void* buffer, std::size_t size) noexcept
    : m_begin(static_cast<std::byte*>(buffer)), m_capacity(size), m_committed(size)
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
}

LinearAllocator::LinearAllocator(ArenaRegion& region) noexcept
    : m_begin(region.Base()), m_capacity(region.Size()), m_committed(region.CommittedSize()), m_region(&region)
{
}

LinearAllocator::LinearAllocator(LinearAllocator&& other) noexcept
    : m_begin(std::exchange(other.m_begin, nullptr)),
      m_capacity(std::exchange(other.m_capacity, 0)),
      m_offset(std::exchange(other.m_offset, 0)),
      m_committed(std::exchange(other.m_committed, 0)),
      m_peak(std::exchange(other.m_peak, 0)),
      m_region(std::exchange(other.m_region, nullptr))
{
}

LinearAllocator& LinearAllocator::operator=(LinearAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_begin = std::exchange(other.m_begin, nullptr);
        m_capacity = std::exchange(other.m_capacity, 0);
        m_offset = std::exchange(other.m_offset, 0);
        m_committed = std::exchange(other.m_committed, 0);
        m_peak = std::exchange(other.m_peak, 0);
        m_region = std::exchange(other.m_region, nullptr);
    }
    return *this;
}

bool LinearAllocator::CommitUpTo(std::size_t offset) noexcept
{
    // バッファを管理している場合は m_committed == m_capacity なので、ここには来ない
    GMEM_ASSERT(m_region != nullptr);
    if (!m_region->EnsureCommitted(offset))
    {
        return false; // 予算超過、またはコミットの失敗
    }
    m_committed = m_region->CommittedSize();
    return true;
}

void LinearAllocator::TrimCommitted() noexcept
{
    if (m_region == nullptr)
    {
        return;
    }
    m_region->Shrink(m_offset);
    m_committed = m_region->CommittedSize();
}

} // namespace gmem
```


### メンバ変数

| メンバ | 意味 |
|---|---|
| `m_begin` | 管理するメモリの先頭 |
| `m_capacity` | 管理するメモリの大きさ |
| `m_offset` | 次に切り出す位置（先頭からのバイト数）。使用中のバイト数でもある |
| `m_committed` | 先頭からコミット済みのバイト数（7.6節） |
| `m_peak` | これまでの `m_offset` の最大値 |
| `m_region` | アリーナの領域を管理しているときの領域（7.6節） |

ポインタではなくオフセットで位置を持っているのは、マーカー（7.5節）を単純な整数にできるのと、使用量の計算が引き算なしで済むためです。

### 2つのコンストラクタ

リニアアロケータは、2種類のメモリを管理できます。

- **任意のバッファ**：`LinearAllocator(void* buffer, std::size_t size)`。スタック上の配列や、他のアロケータから確保したメモリを渡せます。たとえば「レベルのロード中だけ使う 16MB の作業領域」を TLSF から確保して、その中をリニアアロケータで使う、といった入れ子の使い方ができます
- **アリーナの領域**：`LinearAllocator(ArenaRegion& region)`。[第5章](chapter05.md)の領域をそのまま渡します

どちらの場合も、リニアアロケータはメモリを**所有しません**。管理するだけです。メモリの寿命は、渡した側が責任を持ちます。

### `Allocate`：速い経路と遅い経路

`Allocate` はヘッダの中にインライン関数として書きました。処理の流れは次のとおりです。

1. アライメントのための詰め物（`padding`）を計算する
2. 詰め物と要求された大きさが、残りに収まるか確かめる
3. コミットが足りなければ、遅い経路（`CommitUpTo`）でコミットする
4. ポインタを計算し、オフセットを進める

ほとんどの呼び出しは、1、2、4 だけを通ります。3 の遅い経路は `GMEM_NOINLINE` を付けた別の関数にして、`[[unlikely]]` を付けた分岐の先に置きました。[第5章](chapter05.md)の `EnsureCommitted` と同じく、速い経路のコードを小さく保つための定番の手法です。

`m_peak` の更新は、確保のたびに比較が1回増えますが、予算を決めるのに役立つので常に記録します。「このフレームの一時データは最大で何 MB 使ったか」が分かれば、領域の大きさを根拠を持って決められます。

### `Deallocate` は何もしない

`Deallocate` は、[第4章](chapter04.md)の `Allocator` concept を満たすために用意していますが、何もしません。ただし、アサートが有効な構成では、渡されたポインタがこのアロケータのものかを `Owns` で確かめます。別のアロケータのポインタを渡すのは明らかなバグなので、早めに見つけます。

`Owns` は、バッファ全体ではなく**確保済みの範囲**（`m_begin` から `m_offset` まで）に含まれるかで判定しています。`Reset` した後のポインタは、たとえバッファの中を指していても「持ち主ではない」と答えます。

### `Reset`

`Reset` は `RewindTo(0)` を呼ぶだけです。オフセットを 0 に戻すと、確保したメモリはすべて解放されたことになります。Debug 構成では、使っていた範囲を `kFreedFill` で埋めます。

`Reset` は、コミットしたメモリを OS に返しません。次のフレームでも同じくらい使うことが多いので、コミットしたままにしておくほうが速いからです。返したいときは `TrimCommitted` を呼びます（7.6節）。

### ムーブ

リニアアロケータはコピーできず、ムーブだけができます。コピーを許すと、2つのアロケータが同じメモリを別々に切り出して、データが重なってしまうからです。ムーブでは `std::exchange` でムーブ元を空の状態に戻すので、ムーブ元から確保しても `nullptr` が返るだけで安全です。

## 7.4 アライメント処理とオーバーフロー対策

### 詰め物

アライメントを守るために、オフセットの前に詰め物を入れます。

```text
1 バイトを確保した後に、64 バイト境界で 8 バイトを確保する

[A|               詰め物 63 バイト              |BBBBBBBB|  空き
 0 1                                            64       72
```

詰め物の大きさは、[第4章](chapter04.md)の `AlignmentPadding` で、**現在のアドレス**から計算します。オフセットではなくアドレスで計算しているのは、バッファの先頭がアライメントにそろっているとは限らないからです。たとえば、先頭が 16 バイト境界のバッファで 64 バイト境界のメモリを要求されたら、オフセットが 0 でも詰め物が必要になることがあります。

詰め物の分はメモリの無駄（内部断片化）になります。大きなアライメントの確保と小さな確保を交互に行うと無駄が増えるので、同じアライメントのものをまとめて確保するのが理想です。

### オーバーフロー対策

残りに収まるかの確認は、次のように書くのが自然に思えます。

```cpp
if (m_offset + padding + size > m_capacity) // 危険
{
    return nullptr;
}
```

しかし、`size` に非常に大きな値（たとえば `SIZE_MAX`）が渡されると、足し算があふれて小さな値になり、確認を通り抜けてしまいます。その結果、バッファの外を指すポインタを返すことになります。大きさが外部のデータ（ファイルの中身など）から来る場合、これは深刻なセキュリティの問題にもなります。

本書の実装では、**引き算で残りの大きさを求めてから比べる**ことで、あふれを防いでいます。

```cpp
const std::size_t remaining = m_capacity - m_offset; // m_offset <= m_capacity なのであふれない
if (padding > remaining || size > remaining - padding) // padding <= remaining を確かめてから引く
{
    return nullptr;
}
```

`m_offset` は常に `m_capacity` 以下なので、`m_capacity - m_offset` はあふれません。`padding <= remaining` を先に確かめているので、`remaining - padding` もあふれません。条件を1つ増やすだけで、どんな値が来ても安全になります。

## 7.5 マーカーとスコープによる部分巻き戻し

`Reset` は全部をまとめて解放しますが、「途中から後ろだけ」を解放したいこともあります。そのための仕組みが**マーカー**です。

```cpp
LinearAllocator::Marker marker = allocator.GetMarker(); // 現在の位置を覚える
// ... 一時的な確保 ...
allocator.RewindTo(marker); // 覚えた位置まで巻き戻す
```

マーカーの実体はオフセットそのものです。`RewindTo` はオフセットをマーカーの値に戻すだけなので、何個確保していても O(1) で解放できます。

ただし、マーカーは**後で取ったものから順に**使う必要があります。マーカー A を取り、マーカー B を取った後で A まで巻き戻すと、B は「現在の位置より先」を指すことになります。その状態で B まで巻き戻すのは誤りなので、アサートで止めます。

### `LinearScope`

マーカーの取得と巻き戻しを手で書くと、関数の途中の `return` で巻き戻しを忘れることがあります。そこで、RAII で自動的に巻き戻す `LinearScope` を用意しました（`LinearAllocator.h` の後半）。

```cpp
void BuildVisibleList(gmem::LinearAllocator& scratch)
{
    gmem::LinearScope scope(scratch); // ここで位置を覚える

    auto* candidates = static_cast<Entity**>(scratch.Allocate(sizeof(Entity*) * 4096));
    // ... candidates を使った処理。途中で return しても大丈夫 ...
} // ここで自動的に巻き戻される
```

関数の中だけで使う作業領域を、`new` を使わずに、スタックの大きさの制限も気にせずに確保できます。この使い方は、[第22章](chapter22.md)でジョブシステムのスクラッチ領域として本格的に使います。

`LinearScope` は入れ子にできます。内側のスコープが先に壊れるので、マーカーは自然に「後で取ったものから順に」使われます。

## 7.6 アリーナの領域との連携（必要時コミット）

[第5章](chapter05.md)の `OnDemand` の領域を渡すと、リニアアロケータは使った分だけコミットします。

リニアアロケータは、先頭から順にしかメモリを使わないので、「先頭から何バイトまでコミット済みか」という1つの値だけで、コミットの状態を表せます。これは `ArenaRegion::EnsureCommitted` の設計と完全に一致しています。

`m_committed` には、領域のコミット済みの大きさを**コピーして**持っています。毎回 `m_region->CommittedSize()` を読みに行くと、ポインタをたどるメモリアクセスが1回増えるからです。任意のバッファを管理する場合は、コンストラクタで `m_committed = m_capacity` にしておくので、遅い経路には決して入りません。

### `TrimCommitted`

`TrimCommitted` は、現在のオフセットより後ろのコミットを解除して、物理メモリを OS に返します。

```cpp
// レベルのアンロード
levelAllocator.Reset();
levelAllocator.TrimCommitted(); // レベル用のメモリを OS に返す
```

`m_committed` をコピーして持っているため、領域の `Shrink` を直接呼ぶと、アロケータが持つ値と実際の状態がずれてしまいます。コミットを解除するときは、必ずアロケータの `TrimCommitted` を通してください。

## 7.7 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -35,21 +35,24 @@
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
+    <ClInclude Include="include\gmem\DebugFill.h" />
+    <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
+    <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -41,12 +41,13 @@
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
+    <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
```


### テストコード

**`Tests/LinearAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <limits>
#include <utility>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::LinearAllocator>);
static_assert(gmem::OwningAllocator<gmem::LinearAllocator>);
static_assert(gmem::ResettableAllocator<gmem::LinearAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

// アリーナの領域を管理するリニアアロケータの環境
template <gmem::CommitPolicy Policy>
struct LinearEnv
{
    static constexpr bool kCanDeallocate = false;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    LinearEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Linear", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::LinearAllocator(*region);
    }

    gmem::LinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::LinearAllocator allocator;
};

using LinearUpfrontEnv = LinearEnv<gmem::CommitPolicy::Upfront>;
using LinearOnDemandEnv = LinearEnv<gmem::CommitPolicy::OnDemand>;

// マクロの引数に Types<A, B> を直接書くと、カンマで引数が分かれてしまうので別名を付ける
using LinearEnvs = ::testing::Types<LinearUpfrontEnv, LinearOnDemandEnv>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Linear, AllocatorConformanceTest, LinearEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// バッファを管理するリニアアロケータのテスト
//------------------------------------------------------------------------------

namespace {

class LinearAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::LinearAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST(LinearAllocatorDefaultTest, DefaultConstructedReturnsNull)
{
    gmem::LinearAllocator allocator;
    EXPECT_EQ(allocator.Capacity(), 0u);
    EXPECT_EQ(allocator.Allocate(1), nullptr);
}

TEST_F(LinearAllocatorTest, AllocationsAreContiguous)
{
    auto* a = static_cast<std::byte*>(m_allocator.Allocate(16, 16));
    auto* b = static_cast<std::byte*>(m_allocator.Allocate(16, 16));
    auto* c = static_cast<std::byte*>(m_allocator.Allocate(32, 16));

    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, a + 16); // 確保した順に、隙間なく並ぶ
    EXPECT_EQ(c, b + 16);
    EXPECT_EQ(m_allocator.Used(), 64u);
}

TEST_F(LinearAllocatorTest, PaddingIsInsertedForAlignment)
{
    void* a = m_allocator.Allocate(1, 1);
    void* b = m_allocator.Allocate(8, 64);

    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, m_buffer + 64); // 1 バイトの後ろに 63 バイトの詰め物が入る
    EXPECT_EQ(m_allocator.Used(), 72u);
}

TEST_F(LinearAllocatorTest, ExactFitSucceedsAndOneMoreByteFails)
{
    EXPECT_NE(m_allocator.Allocate(1000, 1), nullptr);
    EXPECT_NE(m_allocator.Allocate(24, 1), nullptr); // ちょうど 1024 バイト
    EXPECT_EQ(m_allocator.Remaining(), 0u);
    EXPECT_EQ(m_allocator.Allocate(1, 1), nullptr);
}

TEST_F(LinearAllocatorTest, FailureDoesNotChangeState)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto used = m_allocator.Used();

    EXPECT_EQ(m_allocator.Allocate(2000), nullptr);
    EXPECT_EQ(m_allocator.Used(), used); // 失敗しても位置は進まない
    EXPECT_NE(m_allocator.Allocate(100), nullptr);
}

TEST_F(LinearAllocatorTest, HugeSizeDoesNotOverflow)
{
    ASSERT_NE(m_allocator.Allocate(1, 1), nullptr);
    // offset + size があふれて小さな値になると、誤って成功してしまう
    EXPECT_EQ(m_allocator.Allocate(std::numeric_limits<std::size_t>::max()), nullptr);
    EXPECT_EQ(m_allocator.Allocate(std::numeric_limits<std::size_t>::max() - 8, 16), nullptr);
}

TEST_F(LinearAllocatorTest, ResetReusesSameMemory)
{
    void* first = m_allocator.Allocate(100);
    ASSERT_NE(m_allocator.Allocate(200), nullptr);

    m_allocator.Reset();
    EXPECT_EQ(m_allocator.Used(), 0u);
    EXPECT_EQ(m_allocator.Allocate(100), first);
}

TEST_F(LinearAllocatorTest, RewindToMarker)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto marker = m_allocator.GetMarker();

    void* temp = m_allocator.Allocate(200);
    ASSERT_NE(temp, nullptr);
    ASSERT_NE(m_allocator.Allocate(300), nullptr);

    m_allocator.RewindTo(marker);
    EXPECT_EQ(m_allocator.Used(), marker);
    EXPECT_EQ(m_allocator.Allocate(200), temp); // マーカーの後ろから再利用される
}

TEST_F(LinearAllocatorTest, ScopeRewindsOnExit)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    const auto before = m_allocator.Used();
    {
        gmem::LinearScope scope(m_allocator);
        ASSERT_NE(m_allocator.Allocate(500), nullptr);
        EXPECT_GT(m_allocator.Used(), before);
    }
    EXPECT_EQ(m_allocator.Used(), before);
}

TEST_F(LinearAllocatorTest, PeakUsedSurvivesReset)
{
    ASSERT_NE(m_allocator.Allocate(300, 1), nullptr);
    m_allocator.Reset();
    ASSERT_NE(m_allocator.Allocate(100, 1), nullptr);

    EXPECT_EQ(m_allocator.Used(), 100u);
    EXPECT_EQ(m_allocator.PeakUsed(), 300u);
}

TEST_F(LinearAllocatorTest, OwnsOnlyAllocatedRange)
{
    void* p = m_allocator.Allocate(64);
    EXPECT_TRUE(m_allocator.Owns(p));
    EXPECT_FALSE(m_allocator.Owns(m_buffer + 512)); // バッファの中でも、まだ確保していない場所
    m_allocator.Reset();
    EXPECT_FALSE(m_allocator.Owns(p)); // Reset の後は持ち主ではない
}

TEST_F(LinearAllocatorTest, MoveTransfersState)
{
    void* p = m_allocator.Allocate(64);
    gmem::LinearAllocator moved = std::move(m_allocator);

    EXPECT_TRUE(moved.Owns(p));
    EXPECT_EQ(moved.Used(), 64u);
    EXPECT_EQ(m_allocator.Capacity(), 0u); // ムーブ元は空になる
    EXPECT_EQ(m_allocator.Allocate(1), nullptr);
}

TEST_F(LinearAllocatorTest, DebugFillMarksAllocatedAndFreedMemory)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(16));
    EXPECT_EQ(p[0], gmem::kAllocatedFill);
    EXPECT_EQ(p[15], gmem::kAllocatedFill);

    m_allocator.Reset();
    EXPECT_EQ(p[0], gmem::kFreedFill);
    EXPECT_EQ(p[15], gmem::kFreedFill);
#endif
}

TEST_F(LinearAllocatorTest, DeallocateForeignPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;

    int local = 0;
    m_allocator.Deallocate(&local);
    EXPECT_EQ(catcher.Count(), 1);
}

TEST(LinearAllocatorDeathTest, RewindForwardAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator allocator(buffer, sizeof(buffer));

    const auto marker = allocator.GetMarker();
    ASSERT_NE(allocator.Allocate(100), nullptr);
    const auto later = allocator.GetMarker();
    allocator.RewindTo(marker);

    // 巻き戻した後に、それより先のマーカーへ「巻き戻す」のは誤り
    EXPECT_DEATH(allocator.RewindTo(later), "marker <= m_offset");
}

TEST_F(LinearAllocatorTest, WorksThroughIAllocator)
{
    gmem::AllocatorAdapter adapter(m_allocator, "Linear");
    gmem::IAllocator& allocator = adapter;

    void* p = allocator.Allocate(32);
    EXPECT_TRUE(allocator.Owns(p));
    allocator.Deallocate(p);
}

//------------------------------------------------------------------------------
// アリーナの領域を管理するリニアアロケータのテスト
//------------------------------------------------------------------------------

namespace {

class LinearRegionTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 16_MiB}).has_value());
    }

    gmem::MemoryArena m_arena;
};

} // namespace

TEST_F(LinearRegionTest, CommitsOnDemandAsItGrows)
{
    gmem::ArenaRegion* region = *m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::LinearAllocator allocator(*region);
    EXPECT_EQ(region->CommittedSize(), 0u);

    ASSERT_NE(allocator.Allocate(100), nullptr);
    EXPECT_EQ(region->CommittedSize(), 64_KiB);

    ASSERT_NE(allocator.Allocate(100_KiB), nullptr); // 先頭から約 100KB → 64KB 単位に切り上げて 128KB
    EXPECT_EQ(region->CommittedSize(), 128_KiB);
}

TEST_F(LinearRegionTest, ReturnsNullWhenBudgetIsExceeded)
{
    gmem::ArenaRegion* region =
        *m_arena.CreateRegion({.name = "Small", .size = 128_KiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    gmem::LinearAllocator allocator(*region);

    EXPECT_NE(allocator.Allocate(100_KiB), nullptr);
    EXPECT_EQ(allocator.Allocate(100_KiB), nullptr); // 領域の大きさが予算
}

TEST_F(LinearRegionTest, TrimCommittedReturnsUnusedPages)
{
    gmem::ArenaRegion* region = *m_arena.CreateRegion({
        .name = "Level",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::LinearAllocator allocator(*region);

    ASSERT_NE(allocator.Allocate(512_KiB), nullptr);
    EXPECT_EQ(region->CommittedSize(), 512_KiB);

    allocator.Reset();
    allocator.TrimCommitted();
    EXPECT_EQ(region->CommittedSize(), 0u);

    // デコミットした後も、また使える（必要な分がコミットし直される）
    void* p = allocator.Allocate(4_KiB);
    ASSERT_NE(p, nullptr);
    gmem::test::FillPattern(p, 4_KiB, 7);
    EXPECT_TRUE(gmem::test::CheckPattern(p, 4_KiB, 7));
}
```


### 共通テスト

ファイルの先頭で、[第6章](chapter06.md)の共通テストを実体化しています。環境クラスをテンプレートにして、`Upfront` の領域と `OnDemand` の領域の2種類で同じテストを走らせます。

```cpp
using LinearEnvs = ::testing::Types<LinearUpfrontEnv, LinearOnDemandEnv>;
INSTANTIATE_TYPED_TEST_SUITE_P(Linear, AllocatorConformanceTest, LinearEnvs);
```

最初は `INSTANTIATE_TYPED_TEST_SUITE_P` の引数に `::testing::Types<LinearUpfrontEnv, LinearOnDemandEnv>` を直接書いたのですが、大量のコンパイルエラーになりました。マクロの引数は、丸かっこの外にあるカンマで区切られます。`<` と `>` は丸かっこではないので、`Types<A, B>` の中のカンマで引数が2つに分かれてしまったのです。型に別名を付けてから渡すのが定番の回避方法です。

リニアアロケータは個別に解放できないので、環境クラスで `kCanDeallocate = false` を宣言しています。共通テストの `RepeatedAllocateDeallocateDoesNotLeak` は飛ばされ、`ReturnsNullWhenExhausted`、`OwnsOnlyItsOwnMemory`、`CanAllocateAfterReset` は、リニアアロケータが `Owns` と `Reset` を持っているので実行されます。

### リニアアロケータ固有のテスト

主なテストは次のとおりです。

| テスト | 確かめること |
|---|---|
| `AllocationsAreContiguous` | 確保した順に、隙間なく並ぶ |
| `PaddingIsInsertedForAlignment` | 1 バイトの後に 64 バイト境界を要求すると、63 バイトの詰め物が入る |
| `ExactFitSucceedsAndOneMoreByteFails` | ちょうど容量まで確保でき、1 バイトでも超えると失敗する |
| `FailureDoesNotChangeState` | 失敗した確保はオフセットを進めない |
| `HugeSizeDoesNotOverflow` | `SIZE_MAX` を渡しても、あふれて成功することがない |
| `RewindToMarker` / `ScopeRewindsOnExit` | マーカーとスコープで部分的に巻き戻せる |
| `DebugFillMarksAllocatedAndFreedMemory` | Debug 構成で、確保したメモリが `0xCD`、解放したメモリが `0xDD` になる |
| `RewindForwardAborts` | 現在より先のマーカーへの巻き戻しはアサートで止まる（Death Test） |
| `CommitsOnDemandAsItGrows` | `OnDemand` の領域で、使った分だけ 64KB 単位でコミットされる |
| `TrimCommittedReturnsUnusedPages` | `TrimCommitted` でコミットが解除され、その後も使える |

境界値のテスト（ちょうど容量、1 バイト超過、`SIZE_MAX`）は、アロケータのテストで最も大切なものです。バグの多くは境界で起きます。

## 7.8 ベンチマーク

### 共通ベンチマークへの追加

本章では、2つのベンチマークを共通ベンチマークのヘッダに追加します。どちらも、共通マクロ `GMEM_ALLOCATOR_BENCHMARKS` には含めず、必要な章で個別に登録して使います。

- **`BM_FrameScenario`**：ゲームらしい大きさのブロックを1万個確保して使い、フレームの終わりに全部捨てる。`Reset` を持つアロケータは `Reset` で、持たないアロケータは1つずつ `Deallocate` で捨てます
- **`BM_ListTraversal`**：連結リストのノードを 20 万個確保し、**たどる時間だけ**を測る。ノードの確保の合間に、他のシステムが `malloc` で大きさのばらばらなメモリを確保・解放する状況を再現しています

比較のために、`MallocEnv` を `BaselineBenchmarks.cpp` から共通ヘッダに移しました。

**`Benchmarks/AllocatorBenchmarks.h`**（変更）

```diff
@@ -16,21 +16,36 @@
 // ResettableAllocator（リニアなど）は、各繰り返しの最後に Reset する。Reset の時間も計測に含む。
 //------------------------------------------------------------------------------
 
 #include "AllocationTrace.h"
 
 #include "gmem/Allocator.h"
+#include "gmem/MallocAllocator.h"
 
 #include <benchmark/benchmark.h>
 
 #include <cstddef>
 #include <cstdint>
+#include <cstdlib>
+#include <random>
+#include <type_traits>
 #include <vector>
 
 namespace gmem::bench {
 
+// 比較の基準になる MallocAllocator の環境
+struct MallocEnv
+{
+    MallocAllocator& Get()
+    {
+        return allocator;
+    }
+
+    MallocAllocator allocator;
+};
+
 // 個別に解放できないアロケータは、繰り返しの区切りで Reset する
 template <class A>
 void ResetIfPossible(A& allocator) noexcept
 {
     if constexpr (ResettableAllocator<A>)
     {
@@ -132,12 +147,116 @@ void BM_GameLikeTrace(benchmark::State& state)
         benchmark::DoNotOptimize(slots.data());
         ResetIfPossible(allocator);
     }
     state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
 }
 
+//------------------------------------------------------------------------------
+// 個別に登録して使うベンチマーク（共通マクロには含めない）
+//------------------------------------------------------------------------------
+
+// 1フレームの一時データ：ゲームらしい大きさのブロックを count 個確保して使い、フレームの終わりに全部捨てる
+template <class Env>
+void BM_FrameScenario(benchmark::State& state)
+{
+    const auto count = static_cast<std::size_t>(state.range(0));
+    std::vector<std::uint32_t> sizes(count);
+    std::mt19937 rng(42);
+    for (auto& size : sizes)
+    {
+        size = SampleGameLikeSize(rng);
+    }
+
+    Env env;
+    auto& allocator = env.Get();
+    std::vector<void*> blocks(count);
+
+    for (auto _ : state)
+    {
+        for (std::size_t i = 0; i < count; ++i)
+        {
+            blocks[i] = allocator.Allocate(sizes[i], kDefaultAlignment);
+            static_cast<std::byte*>(blocks[i])[0] = std::byte{1}; // 使ったことにする
+        }
+        benchmark::ClobberMemory();
+
+        // フレームの終わり：個別に解放するか、まとめて捨てる
+        if constexpr (ResettableAllocator<std::remove_reference_t<decltype(allocator)>>)
+        {
+            allocator.Reset();
+        }
+        else
+        {
+            for (void* block : blocks)
+            {
+                allocator.Deallocate(block);
+            }
+        }
+    }
+    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
+}
+
+// 確保した後のアクセスの速さ：連結リストのノードを確保し、たどる時間だけを測る。
+// ノードの確保の合間に、他のシステムが malloc で大きさのばらばらなメモリを確保・解放する。
+template <class Env>
+void BM_ListTraversal(benchmark::State& state)
+{
+    struct Node
+    {
+        Node* next;
+        std::uint64_t payload[7]; // ノード全体で 64 バイト
+    };
+    const auto count = static_cast<std::size_t>(state.range(0));
+
+    Env env;
+    auto& allocator = env.Get();
+    std::mt19937 rng(7);
+    std::vector<void*> noise;
+
+    Node* head = nullptr;
+    Node** tail = &head;
+    for (std::size_t i = 0; i < count; ++i)
+    {
+        auto* node = static_cast<Node*>(allocator.Allocate(sizeof(Node), alignof(Node)));
+        *node = Node{nullptr, {i}};
+        *tail = node;
+        tail = &node->next;
+
+        noise.push_back(std::malloc(SampleGameLikeSize(rng))); // 他のシステムの確保
+        if (rng() % 2 == 0)
+        {
+            const std::size_t victim = rng() % noise.size(); // 他のシステムの解放（穴があく）
+            std::free(noise[victim]);
+            noise[victim] = noise.back();
+            noise.pop_back();
+        }
+    }
+
+    for (auto _ : state)
+    {
+        std::uint64_t sum = 0;
+        for (const Node* node = head; node != nullptr; node = node->next)
+        {
+            sum += node->payload[0];
+        }
+        benchmark::DoNotOptimize(sum);
+    }
+    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
+
+    for (void* p : noise)
+    {
+        std::free(p);
+    }
+    for (Node* node = head; node != nullptr;)
+    {
+        Node* next = node->next;
+        allocator.Deallocate(node);
+        node = next;
+    }
+}
+
 } // namespace gmem::bench
 
 // 共通ベンチマークをまとめて登録する。
 // BENCHMARK_TEMPLATE は関数名をトークンとして連結するので、名前空間付きの名前を渡せない。
 // そこで using 宣言で関数名を持ち込んでから登録する。
 #define GMEM_ALLOCATOR_BENCHMARKS(Env)                                             \
```


**`Benchmarks/BaselineBenchmarks.cpp`**（変更）

```diff
@@ -1,10 +1,8 @@
 #include "AllocatorBenchmarks.h"
 
-#include "gmem/MallocAllocator.h"
-
 #include <benchmark/benchmark.h>
 
 #include <cstdlib>
 
 // 比較の基準（ベースライン）として、malloc / free の速さを測る。
 static void BM_MallocFree(benchmark::State& state)
@@ -29,22 +27,9 @@ static void BM_NewDelete(benchmark::State& state)
         benchmark::DoNotOptimize(p);
         delete[] p;
     }
 }
 BENCHMARK(BM_NewDelete)->RangeMultiplier(4)->Range(16, 4096);
 
-namespace {
-
-// 共通ベンチマークのための MallocAllocator の環境
-struct MallocEnv
-{
-    gmem::MallocAllocator& Get()
-    {
-        return allocator;
-    }
-
-    gmem::MallocAllocator allocator;
-};
-
-} // namespace
-
+// MallocEnv は AllocatorBenchmarks.h で定義している
+using gmem::bench::MallocEnv;
 GMEM_ALLOCATOR_BENCHMARKS(MallocEnv);
```


### リニアアロケータのベンチマーク

**`Benchmarks/LinearAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

using namespace gmem::literals;

namespace {

// アリーナの領域を管理するリニアアロケータの環境。
// ゲームらしいトレースの確保の合計（約 34MB）が余裕を持って収まる大きさにし、起動時にページに触れておく
struct LinearEnv
{
    LinearEnv()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        region = *arena.CreateRegion({.name = "Linear", .size = 128_MiB, .prefault = true});
        allocator = gmem::LinearAllocator(*region);
    }

    gmem::LinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::LinearAllocator allocator;
};

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(LinearEnv);

using gmem::bench::BM_FrameScenario;
using gmem::bench::BM_ListTraversal;
using gmem::bench::MallocEnv;

// 1フレームの一時データ（確保して使い、まとめて捨てる）
BENCHMARK_TEMPLATE(BM_FrameScenario, MallocEnv)->Arg(10'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_FrameScenario, LinearEnv)->Arg(10'000)->Unit(benchmark::kMicrosecond);

// 確保した後のアクセスの速さ（20 万ノード ≒ 12.8MB の連結リストをたどる）
BENCHMARK_TEMPLATE(BM_ListTraversal, MallocEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_ListTraversal, LinearEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);

// 一時的な作業領域：LinearScope で関数の中だけ使う
static void BM_LinearScope_TemporaryBuffer(benchmark::State& state)
{
    LinearEnv env;
    gmem::LinearAllocator& allocator = env.Get();

    for (auto _ : state)
    {
        gmem::LinearScope scope(allocator);
        auto* buffer = static_cast<float*>(allocator.Allocate(256 * sizeof(float), 64));
        buffer[0] = 1.0f;
        benchmark::DoNotOptimize(buffer);
    }
}
BENCHMARK(BM_LinearScope_TemporaryBuffer);
```


環境クラスでは、128MB の領域を `prefault` 付きで作っています。ゲームらしいトレースは約 10 万回の操作のうち約 5 万 4 千回が確保で、その合計は約 34MB です。リニアアロケータは途中で解放しないので、全部が余裕を持って収まる大きさが必要です。

**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -40,12 +40,13 @@
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
+    <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
```


### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="<MallocEnv>|<LinearEnv>|LinearScope" --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

中央値をまとめると、次のようになりました（経過時間）。

| ベンチマーク | `MallocEnv` | `LinearEnv` | 速さの比 |
|---|---|---|---|
| `BM_AllocDealloc/64` | 55.5 ns | 3.75 ns | 約 15 倍 |
| `BM_Batch_LIFO/1000` | 68.6 µs | 2.08 µs | 約 33 倍 |
| `BM_Batch_FIFO/1000` | 65.1 µs | 2.09 µs | 約 31 倍 |
| `BM_GameLikeTrace` | 6,055 µs | 486 µs | 約 12 倍 |
| `BM_FrameScenario/10000` | 1,115 µs | 23.7 µs | 約 47 倍 |
| `BM_ListTraversal/200000`（たどる時間） | 2,595 µs | 754 µs | 約 3.4 倍 |

`BM_AllocDealloc` の `LinearEnv` には、毎回の `Reset` の時間も含まれています。それでも1回あたり 4ns を切りました。`BM_LinearScope_TemporaryBuffer`（スコープを作り、64 バイト境界で 1KB を確保し、スコープを抜ける）も約 4ns でした。

結果から分かることを整理します。

**確保と解放のコストがほぼ消える。** `BM_FrameScenario` では、1万個の確保と後片付けが 24µs で終わりました。1個あたり約 2.4ns です。`malloc` では 1.1ms、60fps のフレーム予算の約 7% を使います。リニアアロケータなら 0.15% です。「まとめて捨てられるメモリ」を見つけてリニアアロケータに移すだけで、これだけの時間が浮きます。

**`BM_GameLikeTrace` でも 12 倍速い。** このトレースは解放の順番がばらばらなので、本来はリニアアロケータに向きません。リニアアロケータは解放を無視して進み続けるだけなので、同時に生きているのは最大 4096 ブロックなのに、メモリを約 34MB も使ってしまいます。速さの比較としては公平ではありませんが、「メモリを余分に使ってよいなら、どれだけ速くできるか」の上限の目安になります。

**確保した後の処理も速くなる。** `BM_ListTraversal` では、リストをたどる時間そのものが 3.4 倍速くなりました。リニアアロケータで確保したノードはメモリ上に連続して並ぶので、[第3章](chapter03.md)の学習ベンチマークで見たように、ハードウェアプリフェッチが効きます。`malloc` で確保したノードは、他のシステムの確保と混ざって散らばるため、たどるたびにキャッシュミスが起きます。**専用のアロケータを使うと、確保が速くなるだけでなく、データの局所性が良くなる**という効果は、確保の速さ以上に重要なことがあります。

## 7.9 使いどころ

### 向いている場面

| 場面 | 使い方 |
|---|---|
| **起動時に作る永続データ** | エンジンのサブシステム、設定、共通アセット。解放しないか、終了時に `Reset` する |
| **ロード時のデータ** | レベルのロード中に作るデータを1つのリニアアロケータに置き、アンロードで `Reset` |
| **フレームの一時データ** | 描画コマンド、カリング結果など。フレームの終わりに `Reset`（[第10章](chapter10.md)で専用のアロケータにする） |
| **関数の中の作業領域** | `LinearScope` で、関数を抜けるときに自動で巻き戻す |
| **ファイルの読み込み** | アセットファイルを丸ごと読み込み、[第3章](chapter03.md)の `std::start_lifetime_as` で中身を直接使う |

### 向いていない場面

- **寿命がばらばらなオブジェクト**：敵や弾のように、個別のタイミングで消えるオブジェクト。解放しても再利用されないので、メモリが増え続けます。[第11章](chapter11.md)のプールや[第13章](chapter13.md)の TLSF を使います
- **デストラクタが必要なオブジェクト**：`Reset` はメモリを解放するだけで、デストラクタを呼びません。`std::string` や `std::vector` のように、自分でメモリを確保しているオブジェクトを置くと、そのメモリがリークします。デストラクタを呼ぶ仕組みは[第25章](chapter25.md)のスコープスタックで作ります。それまでは、リニアアロケータにはトリビアルに破棄できる型（POD のような単純な型）だけを置くようにしましょう
- **複数のスレッドから使う場面**：本章のリニアアロケータはスレッドセーフではありません。[第19章](chapter19.md)でアトミック版を作ります

### 「解放しない」という設計

リニアアロケータを使いこなすコツは、「個別に解放しなくて済むように、寿命でデータを分ける」ことです。たとえば、レベルのロード中に作る一時的なデータと、レベルが終わるまで残るデータを、同じアロケータに混ぜてしまうと、一時的なデータの分だけメモリが無駄になります。前者をスコープ付きの作業用アロケータに、後者をレベル用のアロケータに分ければ、どちらもリニアアロケータで済みます。

次章では、リニアアロケータを少しだけ拡張して、確保と逆の順番で個別に解放できる**スタックアロケータ**を作ります。

## まとめ

- リニアアロケータは、オフセットを進めるだけで確保する。個別の解放はできないが、`Reset` で全部を、マーカーで途中から後ろを、O(1) でまとめて解放できる
- 残りの容量との比較は、引き算で行ってオーバーフローを防ぐ
- Debug 構成では、確保したメモリを `0xCD`、解放したメモリを `0xDD` で埋めて、解放後の使用を見つけやすくした
- `OnDemand` の領域と組み合わせると、使った分だけコミットされる。`TrimCommitted` で物理メモリを返せる
- `malloc` と比べて、フレームの一時データのパターンで約 47 倍、確保したデータをたどる速さでも約 3.4 倍速かった
- デストラクタは呼ばれないので、トリビアルに破棄できる型だけを置く
