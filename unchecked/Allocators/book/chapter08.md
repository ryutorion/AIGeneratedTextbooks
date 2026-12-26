# 第8章 スタックアロケータ

[← 前章：リニアアロケータ](chapter07.md) ｜ [目次へ戻る](README.md) ｜ [次章：ダブルエンドスタックアロケータ →](chapter09.md)

[第7章](chapter07.md)のリニアアロケータは、個別の解放ができませんでした。マーカーを使えば途中から後ろをまとめて解放できますが、そのためには利用者がマーカーを取っておく必要があります。

**スタックアロケータ**は、リニアアロケータに「確保と逆の順番（LIFO：Last In, First Out）なら、1つずつ解放できる」という機能を足したものです。関数の呼び出しとローカル変数の関係（コールスタック）と同じ規則なので、この名前で呼ばれます。

本章では、スタックアロケータを、第7章のリニアアロケータの**上に**作ります。既存の部品を組み合わせて新しいアロケータを作る、という考え方も本章のテーマの1つです。

## 8.1 原理：LIFO 順の解放

スタックアロケータでは、最後に確保したブロックだけを解放できます。

```text
A, B, C を確保:  [AAAA|BBBBBBBB|CCC|            空き            ]
                                   ↑top

C を解放:        [AAAA|BBBBBBBB|                空き            ]
                               ↑top

B を解放:        [AAAA|                         空き            ]
                     ↑top

（A より先に B を解放するのは OK。C より先に B を解放するのは NG）
```

解放するたびに、空き領域の先頭が後ろから戻ってきます。空き領域は常に「一番上より後ろ」の1つだけなので、リニアアロケータと同じく、**断片化は起きません**。

「確保と逆の順番でしか解放できない」という制約は厳しく見えますが、実はプログラムの多くの処理はこの順番に自然に従っています。

- 関数の中で確保して、関数を抜ける前に解放する（入れ子の関数呼び出しは自然に LIFO になる）
- レベルのロードで、レベル全体 → エリア → 部屋 と確保し、部屋 → エリア → レベル の順に捨てる
- 一時的な作業領域を確保して、使い終わったら解放する

## 8.2 ヘッダ方式・フッタ方式・マーカー方式

LIFO 順に解放するには、「このブロックを解放したら、一番上をどこに戻せばよいか」を知る必要があります。この情報の持ち方には、3つの方式があります。

**マーカー方式。** 利用者がマーカーを取っておき、それを使って巻き戻します。アロケータは管理情報を持たないので、メモリの無駄がありません。第7章のリニアアロケータの `GetMarker` / `RewindTo` がこれです。ただし、ブロックの解放に、ポインタではなくマーカーが必要です。`Deallocate(ptr)` という普通のインターフェースでは使えません。

**ヘッダ方式。** 各ブロックの**前**に、小さなヘッダを置きます。ヘッダには「このブロックを確保する前の位置」を記録します。解放するときは、ポインタの少し前を読んでヘッダを取り出します。最も一般的な方式です。

```text
[詰め物|ヘッダ|ブロック A][詰め物|ヘッダ|ブロック B]
              ↑ptr A                    ↑ptr B
```

ヘッダをブロックの直前に置くには、アライメントの計算が少し複雑になります。ブロックの先頭をそろえるために、「ヘッダの大きさを確保したうえで、その後ろがそろう位置」を探す必要があるからです。

**フッタ方式。** 各ブロックの**後ろ**に、管理情報（フッタ）を置きます。

```text
[詰め物|ブロック A|フッタ A][詰め物|ブロック B|フッタ B]
                                             ↑top（一番上のフッタ）
```

一見すると、ポインタからフッタを見つけられないので不便に思えます。しかし、スタックアロケータで解放できるのは**一番上のブロックだけ**です。一番上のブロックのフッタは常に「使用中の領域の末尾」にあるので、アロケータが一番上のフッタへのポインタを1つ持っていれば、ブロックのポインタからフッタを探す必要はありません。

本書では、フッタ方式を選びます。理由は、**リニアアロケータの確保をそのまま2回呼ぶだけで実装できる**からです。ブロックを確保し、続けてフッタを確保すれば、フッタは自然にブロックの直後に置かれます。アライメントの計算はリニアアロケータが済ませてくれます。

| 方式 | 1回あたりのメモリの無駄 | `Deallocate(ptr)` で解放できるか | LIFO 違反を検出できるか |
|---|---|---|---|
| マーカー | なし | できない | できない |
| ヘッダ | ヘッダ＋詰め物 | できる | 工夫が必要 |
| フッタ（本書） | フッタ（24 バイト）＋詰め物 | できる | できる |

## 8.3 実装：リニアアロケータの上に作る

**`Allocators/include/gmem/StackAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/LinearAllocator.h"

#include <cstddef>
#include <new>

namespace gmem {

//------------------------------------------------------------------------------
// StackAllocator
//   リニアアロケータに「確保と逆の順番（LIFO）なら個別に解放できる」機能を足したもの。
//   - 確保：リニアアロケータで確保し、ブロックの後ろに小さなフッタを置く
//   - 解放：一番上（最後に確保した）ブロックだけを解放できる。それ以外はアサートに失敗する
//   - マーカーとスコープで、まとめて巻き戻すこともできる
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class StackAllocator
{
    struct Footer;

public:
    // 確保の位置を表す値。GetMarker で取得し、RewindTo で巻き戻す
    struct Marker
    {
        LinearAllocator::Marker linear;
        const Footer* top;
    };

    // 1回の確保ごとに使う管理情報の大きさ（アライメントの詰め物を除く）
    static constexpr std::size_t kFooterSize = 3 * sizeof(void*);

    StackAllocator() noexcept = default;
    StackAllocator(void* buffer, std::size_t size) noexcept : m_linear(buffer, size) {}
    explicit StackAllocator(ArenaRegion& region) noexcept : m_linear(region) {}

    StackAllocator(StackAllocator&& other) noexcept;
    StackAllocator& operator=(StackAllocator&& other) noexcept;
    StackAllocator(const StackAllocator&) = delete;
    StackAllocator& operator=(const StackAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        const LinearAllocator::Marker before = m_linear.GetMarker();

        void* block = m_linear.Allocate(size, alignment);
        if (block == nullptr) [[unlikely]]
        {
            return nullptr;
        }

        // ブロックの直後にフッタを置く。フッタが入らなければ、ブロックの確保も取り消す
        void* footerMemory = m_linear.Allocate(sizeof(Footer), alignof(Footer));
        if (footerMemory == nullptr) [[unlikely]]
        {
            m_linear.RewindTo(before);
            return nullptr;
        }

        m_top = ::new (footerMemory) Footer{before, m_top, block};
        return block;
    }

    // 最後に確保したブロックを解放する。それ以外のブロックを渡すとアサートに失敗し、何もしない
    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        if (m_top == nullptr || m_top->block != ptr) [[unlikely]]
        {
            GMEM_ASSERT(false, "StackAllocator は確保と逆の順番（LIFO）でしか解放できません");
            return;
        }

        // RewindTo でフッタも解放される（Debug では埋め尽くされる）ので、先に読み出しておく
        const Footer top = *m_top;
        m_linear.RewindTo(top.before);
        m_top = top.previous;
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_linear.Owns(ptr);
    }

    void Reset() noexcept
    {
        m_linear.Reset();
        m_top = nullptr;
    }

    [[nodiscard]] Marker GetMarker() const noexcept
    {
        return {m_linear.GetMarker(), m_top};
    }

    // marker を取得した後に確保したブロックを、まとめて解放する
    void RewindTo(const Marker& marker) noexcept
    {
        m_linear.RewindTo(marker.linear);
        m_top = marker.top;
    }

    void TrimCommitted() noexcept
    {
        m_linear.TrimCommitted();
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_linear.Capacity();
    }

    // 使用中のバイト数（フッタとアライメントの詰め物を含む）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return m_linear.Used();
    }

    [[nodiscard]] std::size_t Remaining() const noexcept
    {
        return m_linear.Remaining();
    }

    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return m_linear.PeakUsed();
    }

    // 一番上のブロック（次に解放できるブロック）。空なら nullptr
    [[nodiscard]] void* Top() const noexcept
    {
        return m_top != nullptr ? m_top->block : nullptr;
    }

private:
    // ブロックの直後に置く管理情報。一番上のフッタから、前のフッタへとたどれる
    struct Footer
    {
        LinearAllocator::Marker before; // このブロックを確保する前の位置
        const Footer* previous;         // 1つ下のブロックのフッタ
        void* block;                    // このブロックの先頭（LIFO の確認に使う）
    };
    static_assert(sizeof(Footer) == kFooterSize);

    LinearAllocator m_linear;
    const Footer* m_top = nullptr; // 一番上のブロックのフッタ
};

//------------------------------------------------------------------------------
// StackScope
//   作ったときのマーカーを覚えておき、壊れるときにそこまで巻き戻す RAII クラス。
//------------------------------------------------------------------------------

class StackScope
{
public:
    explicit StackScope(StackAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    ~StackScope()
    {
        m_allocator.RewindTo(m_marker);
    }

    StackScope(const StackScope&) = delete;
    StackScope& operator=(const StackScope&) = delete;

private:
    StackAllocator& m_allocator;
    StackAllocator::Marker m_marker;
};

} // namespace gmem
```


**`Allocators/src/StackAllocator.cpp`**（新規）

```cpp
#include "gmem/StackAllocator.h"

#include <utility>

namespace gmem {

StackAllocator::StackAllocator(StackAllocator&& other) noexcept
    : m_linear(std::move(other.m_linear)), m_top(std::exchange(other.m_top, nullptr))
{
}

StackAllocator& StackAllocator::operator=(StackAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_linear = std::move(other.m_linear);
        m_top = std::exchange(other.m_top, nullptr);
    }
    return *this;
}

} // namespace gmem
```


### 合成による実装

`StackAllocator` は、`LinearAllocator` をメンバに持ち、確保と巻き戻しをすべてそれに任せています。スタックアロケータ自身が持つのは、一番上のフッタへのポインタ `m_top` だけです。

リニアアロケータの機能（アライメント、オーバーフロー対策、必要時コミット、デバッグ用の埋め尽くし、ピークの記録）は、すべてそのまま使えます。第7章で書いたテストで確かめた部品を再利用できるので、新しく書くコードも、新しく入るバグも少なくなります。継承ではなく**合成**（メンバとして持つ）にしたのは、リニアアロケータの `RewindTo` などを、フッタと一貫しない形で外から呼ばれないようにするためです。

### フッタ

フッタには3つの値を記録します。

| メンバ | 意味 |
|---|---|
| `before` | このブロックを確保する**前**のリニアアロケータの位置。解放したらここに巻き戻す |
| `previous` | 1つ下のブロックのフッタ。解放した後の新しい `m_top` になる |
| `block` | このブロックの先頭。解放されるポインタが一番上のブロックかを確かめるのに使う |

フッタどうしが `previous` でつながっているので、スタックの中身は「一番上から下へたどれる片方向リスト」になっています。

`kFooterSize` は 24 バイトです。小さなブロックをたくさん確保すると、フッタの分の無駄が目立ちます。16 バイトのブロックなら、使用量はフッタを含めて 40 バイトになり、半分以上が管理情報です。小さなブロックを大量に確保する用途では、ブロックをまとめて1回で確保するか、マーカー方式（リニアアロケータとスコープ）を使うほうが効率的です。

### `Allocate`

1. 現在の位置を `before` として覚える
2. リニアアロケータでブロックを確保する
3. 続けてフッタを確保する。フッタが入らなければ、`before` まで巻き戻してブロックの確保も取り消す
4. フッタを作り、`m_top` をそれに付け替える

3 の取り消しが大切です。ブロックだけが確保されてフッタがない状態を残すと、スタックの構造が壊れます。失敗したときは、アロケータの状態を呼び出す前と完全に同じに戻します。

フッタは、確保したメモリに `::new (footerMemory) Footer{...}` で作っています。[第3章](chapter03.md)で説明したとおり、確保しただけのメモリにはオブジェクトが存在しないので、placement new でオブジェクトの生存期間を開始します。

### `Deallocate`

1. `ptr` が一番上のブロックかを確かめる。違えばアサートに失敗し、何もせずに返る
2. フッタの内容をローカル変数にコピーする
3. リニアアロケータを `before` まで巻き戻し、`m_top` を `previous` に付け替える

2 でフッタをコピーしているのは、3 の巻き戻しでフッタのメモリも解放され、Debug 構成では `0xDD` で埋められてしまうからです。解放した後のメモリを読まないように、必要な値を先に取り出しておきます。

## 8.4 解放順序違反の検出

スタックアロケータで最も起きやすいバグは、**LIFO の順番を守らずに解放する**ことです。順番を守らずに巻き戻すと、まだ使っているブロックの上に、次の確保が重なってしまいます。そして、そのバグが表に出るのは、重なったデータが壊れたときです。

本書の実装では、フッタの `block` と解放されるポインタを比べることで、LIFO の違反を**確実に**検出できます。

| 誤り | 検出のしかた |
|---|---|
| 一番上でないブロックを解放する | `m_top->block != ptr` |
| 同じブロックを2回解放する（二重解放） | 1回目の解放で `m_top` が下に移っているので、2回目は `m_top->block != ptr` |
| 空のスタックで解放する | `m_top == nullptr` |
| 他のアロケータのポインタを解放する | `m_top->block != ptr` |

アサートが有効な構成では、違反した時点で止まります。アサートが無効な構成（Release）では、違反した解放を**無視**します。無視すると、そのブロックは `Reset` されるまで解放されず、メモリが無駄になりますが、使用中のデータが壊れることはありません。壊れたデータで動き続けるより、メモリを少し無駄にするほうが安全だという判断です。

フッタ方式のもう1つの利点は、ヘッダ方式と違って、ブロックの前のメモリを読まずに検出できることです。ヘッダ方式では、間違ったポインタが渡されると、その少し前の「ヘッダのはずのゴミ」を読んでしまい、検出そのものが当てになりません。

## 8.5 マーカーとスコープ

スタックアロケータのマーカーは、リニアアロケータのマーカーと、その時点の `m_top` の組です。巻き戻すと、マーカーより後に確保したブロックがまとめて解放され、一番上は巻き戻した時点のブロックに戻ります。

`StackScope` は第7章の `LinearScope` と同じ RAII クラスです。ブロックを1つずつ `Deallocate` する代わりに、スコープを抜けるときにまとめて解放します。

```cpp
void LoadRoom(gmem::StackAllocator& level, const RoomDesc& desc)
{
    gmem::StackScope temporary(level); // ここより後の確保は、関数を抜けると解放される

    auto* fileBuffer = level.Allocate(desc.fileSize);
    // ... ファイルを読んで解析する ...
}
```

個別の `Deallocate` とスコープは混ぜて使えます。ただし、スコープの中で確保したブロックを、スコープの外に持ち出してはいけません。スコープを抜けた時点で解放されるからです。

## 8.6 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -41,18 +41,20 @@
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
+    <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
+    <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -45,12 +45,13 @@
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
+    <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocatorConformance.h" />
     <ClInclude Include="TestUtil.h" />
```


### テストコード

**`Tests/StackAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"

#include <gtest/gtest.h>

#include <utility>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::StackAllocator>);
static_assert(gmem::OwningAllocator<gmem::StackAllocator>);
static_assert(gmem::ResettableAllocator<gmem::StackAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

template <gmem::CommitPolicy Policy>
struct StackEnv
{
    static constexpr bool kCanDeallocate = true; // LIFO の順番なら個別に解放できる
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    StackEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Stack", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::StackAllocator(*region);
    }

    gmem::StackAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::StackAllocator allocator;
};

using StackEnvs = ::testing::Types<StackEnv<gmem::CommitPolicy::Upfront>, StackEnv<gmem::CommitPolicy::OnDemand>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Stack, AllocatorConformanceTest, StackEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// スタックアロケータ固有のテスト
//------------------------------------------------------------------------------

namespace {

class StackAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::StackAllocator m_allocator{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(StackAllocatorTest, FooterFollowsEachBlock)
{
    ASSERT_NE(m_allocator.Allocate(16, 16), nullptr);
    // ブロック 16 バイト + フッタ 24 バイト
    EXPECT_EQ(m_allocator.Used(), 16u + gmem::StackAllocator::kFooterSize);
}

TEST_F(StackAllocatorTest, LifoDeallocateRestoresUsage)
{
    void* a = m_allocator.Allocate(100);
    const auto usedAfterA = m_allocator.Used();
    void* b = m_allocator.Allocate(200);
    void* c = m_allocator.Allocate(50);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(m_allocator.Top(), c);

    m_allocator.Deallocate(c);
    EXPECT_EQ(m_allocator.Top(), b);
    m_allocator.Deallocate(b);
    EXPECT_EQ(m_allocator.Top(), a);
    EXPECT_EQ(m_allocator.Used(), usedAfterA);

    m_allocator.Deallocate(a);
    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u);
}

TEST_F(StackAllocatorTest, FreedMemoryIsReused)
{
    ASSERT_NE(m_allocator.Allocate(100), nullptr);
    void* b = m_allocator.Allocate(200);
    m_allocator.Deallocate(b);

    EXPECT_EQ(m_allocator.Allocate(200), b); // 解放した場所がそのまま使われる
}

TEST_F(StackAllocatorTest, NonLifoDeallocateAssertsAndIsIgnored)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(100);
    void* b = m_allocator.Allocate(100);
    const auto used = m_allocator.Used();

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a); // 一番上は b なので誤り
    EXPECT_EQ(catcher.Count(), 1);
    EXPECT_EQ(m_allocator.Used(), used); // 何も解放されない
    EXPECT_EQ(m_allocator.Top(), b);
}

TEST(StackAllocatorDeathTest, NonLifoDeallocateAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(16) std::byte buffer[512];
    gmem::StackAllocator allocator(buffer, sizeof(buffer));
    void* a = allocator.Allocate(16);
    ASSERT_NE(allocator.Allocate(16), nullptr);

    EXPECT_DEATH(allocator.Deallocate(a), "LIFO");
}

TEST_F(StackAllocatorTest, DoubleFreeAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    void* a = m_allocator.Allocate(16);
    m_allocator.Deallocate(a);

    gmem::test::ScopedAssertCatcher catcher;
    m_allocator.Deallocate(a); // スタックは空なので誤り
    EXPECT_EQ(catcher.Count(), 1);
}

TEST_F(StackAllocatorTest, FailsWhenFooterDoesNotFit)
{
    // ブロックは入るがフッタが入らない大きさ
    const std::size_t size = sizeof(m_buffer) - gmem::StackAllocator::kFooterSize + 8;
    EXPECT_EQ(m_allocator.Allocate(size, 8), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u); // 確保は取り消されている

    // フッタまでちょうど入る大きさなら成功する
    EXPECT_NE(m_allocator.Allocate(size - 8, 8), nullptr);
    EXPECT_EQ(m_allocator.Remaining(), 0u);
}

TEST_F(StackAllocatorTest, AlignedBlocks)
{
    for (std::size_t alignment = 1; alignment <= 256; alignment *= 2)
    {
        void* p = m_allocator.Allocate(3, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
    }
}

TEST_F(StackAllocatorTest, MarkerRewindsSeveralBlocksAtOnce)
{
    void* a = m_allocator.Allocate(64);
    const auto marker = m_allocator.GetMarker();
    ASSERT_NE(m_allocator.Allocate(64), nullptr);
    ASSERT_NE(m_allocator.Allocate(64), nullptr);

    m_allocator.RewindTo(marker);
    EXPECT_EQ(m_allocator.Top(), a);
    m_allocator.Deallocate(a); // 巻き戻した後も LIFO で解放できる
    EXPECT_EQ(m_allocator.Used(), 0u);
}

TEST_F(StackAllocatorTest, ScopeRewindsOnExit)
{
    void* a = m_allocator.Allocate(64);
    {
        gmem::StackScope scope(m_allocator);
        ASSERT_NE(m_allocator.Allocate(128), nullptr);
        ASSERT_NE(m_allocator.Allocate(128), nullptr);
    }
    EXPECT_EQ(m_allocator.Top(), a);
}

TEST_F(StackAllocatorTest, ResetEmptiesStack)
{
    void* a = m_allocator.Allocate(64);
    ASSERT_NE(a, nullptr);
    m_allocator.Reset();

    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Used(), 0u);
    EXPECT_FALSE(m_allocator.Owns(a));
}

TEST_F(StackAllocatorTest, DebugFillOnDeallocate)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    m_allocator.Deallocate(p);
    EXPECT_EQ(p[0], gmem::kFreedFill);
    EXPECT_EQ(p[31], gmem::kFreedFill);
#endif
}

TEST_F(StackAllocatorTest, MoveTransfersState)
{
    void* a = m_allocator.Allocate(64);
    gmem::StackAllocator moved = std::move(m_allocator);

    EXPECT_EQ(moved.Top(), a);
    EXPECT_EQ(m_allocator.Top(), nullptr);
    EXPECT_EQ(m_allocator.Allocate(1), nullptr);
    moved.Deallocate(a);
    EXPECT_EQ(moved.Used(), 0u);
}

//------------------------------------------------------------------------------
// ゲームでの使い方：レベルのロード
//------------------------------------------------------------------------------

TEST(StackAllocatorUsageTest, LevelLoadWithTemporaryData)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 16_MiB}).has_value());
    gmem::ArenaRegion* region =
        *arena.CreateRegion({.name = "Level", .size = 4_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
    gmem::StackAllocator level(*region);

    // レベルが終わるまで残るデータ
    void* geometry = level.Allocate(1_MiB);
    ASSERT_NE(geometry, nullptr);

    {
        // ロード中だけ使う一時データ（ファイルの読み込みバッファなど）
        gmem::StackScope loading(level);
        ASSERT_NE(level.Allocate(2_MiB), nullptr);
    }
    EXPECT_EQ(level.Top(), geometry); // 一時データは消えている

    // ナビメッシュなど、続けて残すデータ
    void* navMesh = level.Allocate(512_KiB);
    ASSERT_NE(navMesh, nullptr);

    // アンロード：まとめて捨て、物理メモリを返す
    level.Reset();
    level.TrimCommitted();
    EXPECT_EQ(region->CommittedSize(), 0u);
}
```


### 共通テスト

スタックアロケータは LIFO の順番なら個別に解放できるので、環境クラスで `kCanDeallocate = true` を宣言しています。[第6章](chapter06.md)の共通テストは、どれも確保と逆の順番で解放するように書いてあるので、すべてそのまま実行できます。第6章で `LiveBlocksDoNotOverlap` を逆順の解放にしておいたのは、この章のためでした。

### スタックアロケータ固有のテスト

| テスト | 確かめること |
|---|---|
| `FooterFollowsEachBlock` | 16 バイトのブロックの使用量が、フッタを含めて 40 バイトになる |
| `LifoDeallocateRestoresUsage` | 逆順に解放すると、一番上と使用量が1つずつ戻る |
| `FreedMemoryIsReused` | 解放した場所が、次の確保でそのまま使われる |
| `NonLifoDeallocateAssertsAndIsIgnored` | 順番を守らない解放はアサートに失敗し、状態は変わらない |
| `NonLifoDeallocateAborts` | 同じ誤りが、標準のハンドラではプロセスを止める（Death Test） |
| `DoubleFreeAsserts` | 二重解放を検出する |
| `FailsWhenFooterDoesNotFit` | ブロックは入るがフッタが入らないとき、確保が取り消される |
| `MarkerRewindsSeveralBlocksAtOnce` | マーカーで巻き戻した後も、LIFO で解放を続けられる |
| `LevelLoadWithTemporaryData` | レベルのロードでの使い方の例 |

`FailsWhenFooterDoesNotFit` は、8.3節の「フッタが入らなければブロックの確保も取り消す」処理のテストです。こうした失敗の経路は、普通に使っているだけではまず通らないので、意図して境界の値を作ってテストします。

## 8.7 ベンチマーク

**`Benchmarks/StackAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"

#include <benchmark/benchmark.h>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct StackEnv
{
    StackEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Stack", .size = 64_MiB, .prefault = true});
        allocator = gmem::StackAllocator(*region);
    }

    gmem::StackAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::StackAllocator allocator;
};

// 入れ子になった処理：各階層で kBlocksPerLevel 個を確保し、下の階層を処理してから、逆順に解放する。
// シーングラフの再帰的な処理や、ロード処理の入れ子を真似たもの。
constexpr int kDepth = 8;
constexpr int kBlocksPerLevel = 16;

template <class A>
void ProcessLevel(A& allocator, const std::uint32_t* sizes, int depth)
{
    std::array<void*, kBlocksPerLevel> blocks;
    for (int i = 0; i < kBlocksPerLevel; ++i)
    {
        blocks[i] = allocator.Allocate(sizes[i], gmem::kDefaultAlignment);
        static_cast<std::byte*>(blocks[i])[0] = std::byte{1};
    }
    if (depth + 1 < kDepth)
    {
        ProcessLevel(allocator, sizes + kBlocksPerLevel, depth + 1);
    }
    for (int i = kBlocksPerLevel; i > 0; --i)
    {
        allocator.Deallocate(blocks[i - 1]);
    }
}

template <class Env>
void BM_NestedLifo(benchmark::State& state)
{
    std::vector<std::uint32_t> sizes(kDepth * kBlocksPerLevel);
    std::mt19937 rng(3);
    for (auto& size : sizes)
    {
        size = gmem::bench::SampleGameLikeSize(rng);
    }

    Env env;
    auto& allocator = env.Get();
    for (auto _ : state)
    {
        ProcessLevel(allocator, sizes.data(), 0);
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * kDepth * kBlocksPerLevel);
}

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_LIFO;
using gmem::bench::MallocEnv;

// スタックアロケータは LIFO の順番でしか解放できないので、共通ベンチマークのうち
// LIFO の順番で解放するものだけを登録する（BM_Batch_FIFO と BM_GameLikeTrace は契約違反になる）
BENCHMARK_TEMPLATE(BM_AllocDealloc, StackEnv)->RangeMultiplier(4)->Range(16, 4096);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, StackEnv)->Arg(1000);

BENCHMARK_TEMPLATE(BM_NestedLifo, MallocEnv);
BENCHMARK_TEMPLATE(BM_NestedLifo, StackEnv);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -43,12 +43,13 @@
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
+    <ClCompile Include="StackAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
     <ClInclude Include="AllocatorBenchmarks.h" />
   </ItemGroup>
   <ItemGroup>
```


スタックアロケータは LIFO の順番でしか解放できないので、共通ベンチマークのマクロ `GMEM_ALLOCATOR_BENCHMARKS` は使わず、LIFO の順番で解放する `BM_AllocDealloc` と `BM_Batch_LIFO` だけを登録しました。`BM_Batch_FIFO` と `BM_GameLikeTrace` は、スタックアロケータの契約に違反する使い方なので測りません。

代わりに、スタックアロケータが得意な**入れ子の処理**を真似た `BM_NestedLifo` を追加しました。8 階層の再帰で、各階層がゲームらしい大きさのブロックを 16 個確保し、下の階層を処理してから逆順に解放します。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_AllocDealloc<(MallocEnv|LinearEnv|StackEnv)>/64|Batch_LIFO<|NestedLifo" --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

中央値（経過時間）をまとめます。

| ベンチマーク | `MallocEnv` | `LinearEnv` | `StackEnv` |
|---|---|---|---|
| `BM_AllocDealloc/64` | 22.6 ns（cv 46%） | 4.16 ns | 8.65 ns |
| `BM_Batch_LIFO/1000` | 65.0 µs | 2.11 µs | 9.50 µs |
| `BM_NestedLifo`（128 回の確保と解放） | 10.7 µs | ― | 1.14 µs |

`MallocEnv` の `BM_AllocDealloc/64` は、[第6章](chapter06.md)で見たように値が2つに分かれ、今回は速いほうの値が中央値になりました（変動係数 46%）。

**スタックアロケータはリニアアロケータの約2〜4倍のコスト。** 確保のたびにフッタを書き、解放のたびにフッタを読んで巻き戻すので、何もしないリニアアロケータの解放よりは遅くなります。`BM_Batch_LIFO` では差が大きく見えますが、リニアアロケータは 1000 回の `Deallocate` が何もせず、最後に `Reset` を1回するだけなので、比べているものが違います。

**`malloc` と比べると、2.6〜9.4 倍速い。** 最も差が小さいのは `BM_AllocDealloc` で、これは直前に解放したブロックがすぐに再利用される、`malloc` に最も有利なパターンだからです。入れ子の処理では、128 回の確保と解放が約 1.1µs、1回あたり約 9ns でした。`malloc` は約 84ns です。しかも、スタックアロケータの値は安定しています（変動係数 1% 以下）。

**選び方の目安。** 個別の解放が要らず、スコープで済むならリニアアロケータ（とマーカー）が最も速く、メモリの無駄もありません。`Deallocate(ptr)` という普通のインターフェースで LIFO 順に解放したい場合や、LIFO の違反を検出したい場合に、スタックアロケータを使います。

## 8.8 使いどころ

### 向いている場面

| 場面 | 使い方 |
|---|---|
| **レベルデータ** | レベル全体の寿命のデータを積み、一時データは `StackScope` で確保する。アンロードで `Reset` |
| **入れ子の処理** | シーングラフの再帰的な処理、ロード処理の入れ子など、確保と解放が自然に LIFO になる処理 |
| **`IAllocator` を受け取る関数に渡す** | `Deallocate(ptr)` を呼ぶ既存のコードに、LIFO で使われることが分かっている場合だけ渡す |
| **LIFO の規則を守らせたい場面** | 規則に違反したらすぐに止まるので、使い方の誤りを開発中に見つけられる |

### 向いていない場面

- **解放の順番が決まらないオブジェクト**：[第11章](chapter11.md)のプールや[第13章](chapter13.md)の TLSF を使います
- **小さなブロックの大量確保**：フッタの 24 バイトが無駄になります。リニアアロケータとスコープを使うか、ブロックをまとめて確保します
- **2種類の寿命のデータを同時に積みたい場面**：たとえば、レベルのデータとロード中の一時データを交互に確保すると、LIFO の順番が崩れます。次章の**ダブルエンドスタックアロケータ**は、両端からそれぞれ積むことで、この問題を解決します

## まとめ

- スタックアロケータは、確保と逆の順番（LIFO）なら個別に解放できる。断片化は起きない
- 管理情報の持ち方には、マーカー方式、ヘッダ方式、フッタ方式がある。本書は、リニアアロケータの確保を2回呼ぶだけで作れるフッタ方式を選んだ
- フッタに記録したブロックの先頭と比べることで、LIFO の違反と二重解放を確実に検出できる。Release では違反した解放を無視して、データの破壊を防ぐ
- リニアアロケータを合成して作ったので、アライメント、必要時コミット、デバッグ用の埋め尽くしをそのまま再利用できた
- 確保と解放の組は約 9ns。リニアアロケータの約2倍のコストだが、入れ子の処理では `malloc` より約 9 倍速く、値も安定している
