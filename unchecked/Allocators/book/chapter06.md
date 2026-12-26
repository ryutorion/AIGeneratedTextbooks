# 第6章 テストとベンチマークの基盤づくり

[← 前章：システムメモリの一括確保とメモリアリーナ](chapter05.md) ｜ [目次へ戻る](README.md) ｜ [次章：リニアアロケータ →](chapter07.md)

第2部からは、毎章1つ以上のアロケータを作ります。そのたびに「アライメントは守られているか」「ブロックは重なっていないか」「使い切ったら `nullptr` を返すか」といった同じテストを書き、`malloc` と比べるための同じベンチマークを書くのは無駄ですし、書き漏れも起きます。

本章では、**どのアロケータにもそのまま使えるテストとベンチマーク**を用意します。新しいアロケータを作ったら、小さな「環境」クラスを1つ書いて登録するだけで、共通のテストとベンチマークが走るようにします。

## 6.1 GoogleTest の基本

ここまでの章で、GoogleTest の基本的な機能はすでに使ってきました。改めて整理しておきます。

| マクロ | 用途 |
|---|---|
| `TEST(Suite, Name)` | 独立したテスト |
| `TEST_F(Fixture, Name)` | フィクスチャ（準備と後片付けを共有するクラス）を使うテスト |
| `EXPECT_EQ(a, b)` など | 失敗してもテストを続ける確認 |
| `ASSERT_EQ(a, b)` など | 失敗したらそのテストを中断する確認 |
| `GTEST_SKIP()` | テストを飛ばす（結果は SKIPPED） |

`EXPECT_*` と `ASSERT_*` の使い分けが大切です。ポインタが `nullptr` でないことを確かめてから中身を読むような場面では、`ASSERT_NE(p, nullptr)` を使います。`EXPECT_NE` だと、確認に失敗した後もテストが続き、`nullptr` を読んでクラッシュしてしまうからです。

フィクスチャは、[第4章](chapter04.md)の `AssertTest` や[第5章](chapter05.md)の `MemoryArenaTest` のように、`::testing::Test` を継承したクラスです。`SetUp()` がテストの前に、`TearDown()` がテストの後に呼ばれます。テストごとにフィクスチャのオブジェクトが新しく作られるので、テストどうしが影響し合うことはありません。

本章では、さらに次の2つの機能を使います。

- **型パラメータ化テスト**：同じテストを、型を変えて何度も実行する
- **Death Test**：プログラムが異常終了することを確かめる

## 6.2 比較用の `MallocAllocator`

共通のテストとベンチマークを作るには、まず「お手本」になるアロケータが必要です。CRT のヒープを `Allocator` concept に合わせた `MallocAllocator` を作ります。

**`Allocators/include/gmem/MallocAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"

#include <malloc.h>

#include <algorithm>
#include <cstddef>

namespace gmem {

//------------------------------------------------------------------------------
// MallocAllocator
//   CRT のヒープ（_aligned_malloc / _aligned_free）を Allocator concept に合わせたもの。
//   本書の原則（起動時に確保したメモリだけを使う）には従わない。
//   テストとベンチマークで、比較の基準（ベースライン）として使うためだけのもの。
//------------------------------------------------------------------------------

class MallocAllocator
{
public:
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        if (size == 0)
        {
            return nullptr;
        }
        // _aligned_malloc で確保したメモリは _aligned_free で解放する必要があるので、
        // アライメントによらず常に _aligned_malloc を使う
        return ::_aligned_malloc(size, std::max(alignment, kDefaultAlignment));
    }

    void Deallocate(void* ptr) noexcept
    {
        ::_aligned_free(ptr); // nullptr なら何もしない
    }
};

} // namespace gmem
```


このクラスは、実行中に OS のヒープを使うので、本書の原則には従いません。テストでは「共通テストが正しく書けているか」を確かめるお手本として、ベンチマークでは比較の基準として使います。

`malloc` はアライメントを指定できないので、`_aligned_malloc` を使います。`_aligned_malloc` で確保したメモリは `_aligned_free` で解放する決まりがあり、`free` で解放するとヒープが壊れます。そこで、アライメントによらず常に `_aligned_malloc` を使っています。アライメントの最小値を `kDefaultAlignment`（16）にしているのは、`malloc` と同じ保証を与えるためです。

ライブラリのプロジェクトに追加します。

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -35,12 +35,13 @@
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
+    <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
```


## 6.3 型パラメータ化テストで全アロケータ共通の契約をテストする

### 型パラメータ化テストとは

GoogleTest の**型パラメータ化テスト**（type-parameterized tests）は、テストをテンプレートとして書いておき、後から型を指定して実体化する仕組みです。

1. `TYPED_TEST_SUITE_P(Suite)` で、テストスイートを宣言する
2. `TYPED_TEST_P(Suite, Name)` で、テストを書く。テストの中では `TypeParam` が型を表す
3. `REGISTER_TYPED_TEST_SUITE_P(Suite, Name1, Name2, ...)` で、テストを登録する
4. `INSTANTIATE_TYPED_TEST_SUITE_P(Prefix, Suite, Types)` で、型を指定して実体化する

1〜3 をヘッダに書いておけば、4 は別のファイル（各アロケータのテストファイル）に書けます。第7章以降、アロケータを作るたびに 4 の1行を書くだけで、共通のテストがすべて走ります。

### 環境クラス

アロケータによって、作り方（領域を渡す、容量を指定する、など）も、できること（個別に解放できるか、など）も違います。そこで、型パラメータにはアロケータそのものではなく、**環境**クラスを渡すことにしました。環境クラスは、アロケータを準備して `Get()` で返し、アロケータの性質を定数で宣言します。

| メンバ | 意味 |
|---|---|
| `Get()` | テストするアロケータへの参照を返す |
| `kCanDeallocate` | 個別に解放したメモリを再利用できるか（リニアアロケータは `false`） |
| `kMaxAlignment` | 対応する最大のアライメント |
| `kCapacity` | 容量の目安（上限がなければ 0） |

`Owns` と `Reset` を持っているかどうかは、[第4章](chapter04.md)の concept で自動的に判定するので、環境クラスに書く必要はありません。

### 共通テスト

**`Tests/TestUtil.h`**（新規）

```cpp
#pragma once

// テストで共通して使う道具

#include "gmem/Assert.h"

#include <cstddef>
#include <cstdint>

namespace gmem::test {

//------------------------------------------------------------------------------
// メモリの中身の確認
//   確保したブロックごとに違う模様を書き込み、後で模様が残っているか確かめる。
//   ブロックが重なっていたり、アロケータが管理情報で中身を壊したりすると模様が崩れる。
//------------------------------------------------------------------------------

inline std::byte PatternByte(std::uint32_t seed, std::size_t index) noexcept
{
    return static_cast<std::byte>((seed * 31u + static_cast<std::uint32_t>(index) * 7u) & 0xFFu);
}

inline void FillPattern(void* ptr, std::size_t size, std::uint32_t seed) noexcept
{
    auto* bytes = static_cast<std::byte*>(ptr);
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[i] = PatternByte(seed, i);
    }
}

[[nodiscard]] inline bool CheckPattern(const void* ptr, std::size_t size, std::uint32_t seed) noexcept
{
    const auto* bytes = static_cast<const std::byte*>(ptr);
    for (std::size_t i = 0; i < size; ++i)
    {
        if (bytes[i] != PatternByte(seed, i))
        {
            return false;
        }
    }
    return true;
}

//------------------------------------------------------------------------------
// ScopedAssertCatcher
//   生きている間だけアサートのハンドラを差し替え、失敗の回数を数える。
//   アサートに失敗しても処理は続行する（AssertAction::Continue）。
//   ハンドラは関数ポインタなので、同時に使えるのは1つだけ。
//------------------------------------------------------------------------------

class ScopedAssertCatcher
{
public:
    ScopedAssertCatcher() noexcept
    {
        GMEM_ASSERT(s_current == nullptr, "ScopedAssertCatcher は入れ子にできません");
        s_current = this;
        m_previous = SetAssertHandler(&Handler);
    }

    ~ScopedAssertCatcher()
    {
        SetAssertHandler(m_previous);
        s_current = nullptr;
    }

    ScopedAssertCatcher(const ScopedAssertCatcher&) = delete;
    ScopedAssertCatcher& operator=(const ScopedAssertCatcher&) = delete;

    [[nodiscard]] int Count() const noexcept
    {
        return m_count;
    }

private:
    static AssertAction Handler(const AssertInfo&)
    {
        ++s_current->m_count;
        return AssertAction::Continue;
    }

    static inline ScopedAssertCatcher* s_current = nullptr;
    AssertHandler m_previous = nullptr;
    int m_count = 0;
};

} // namespace gmem::test

// アサートが無効な構成では、アサートを確かめるテストを飛ばす
#if GMEM_ENABLE_ASSERTS
#define GMEM_SKIP_IF_ASSERTS_DISABLED() static_cast<void>(0)
#else
#define GMEM_SKIP_IF_ASSERTS_DISABLED() GTEST_SKIP() << "この構成ではアサートが無効です"
#endif
```


**`Tests/AllocatorConformance.h`**（新規）

```cpp
#pragma once

//------------------------------------------------------------------------------
// すべてのアロケータが守るべき契約（第4章）を確かめる、型パラメータ化テスト。
//
// 使い方：アロケータごとに「環境」クラスを作り、テストを実体化する。
//
//   struct LinearEnv
//   {
//       static constexpr bool kCanDeallocate = false;    // 個別に解放して再利用できるか
//       static constexpr std::size_t kMaxAlignment = 256; // 対応する最大のアライメント
//       static constexpr std::size_t kCapacity = 1 << 20; // 容量（上限がなければ 0）
//
//       LinearEnv();                       // アロケータを準備する
//       gmem::LinearAllocator& Get();      // テストするアロケータを返す
//   };
//
//   INSTANTIATE_TYPED_TEST_SUITE_P(Linear, AllocatorConformanceTest, ::testing::Types<LinearEnv>);
//------------------------------------------------------------------------------

#include "TestUtil.h"

#include "gmem/Allocator.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace gmem::test {

template <class Env>
class AllocatorConformanceTest : public ::testing::Test
{
protected:
    auto& Allocator()
    {
        return m_env.Get();
    }

    Env m_env;
};

TYPED_TEST_SUITE_P(AllocatorConformanceTest);

// 返されたメモリは、要求したアライメントにそろっていて、要求した大きさだけ書き込める
TYPED_TEST_P(AllocatorConformanceTest, ReturnsAlignedWritableMemory)
{
    constexpr std::array<std::size_t, 6> kSizes = {1, 7, 16, 33, 100, 1000};

    for (std::size_t alignment = 1; alignment <= TypeParam::kMaxAlignment; alignment *= 2)
    {
        for (const std::size_t size : kSizes)
        {
            void* p = this->Allocator().Allocate(size, alignment);
            ASSERT_NE(p, nullptr) << "size=" << size << " alignment=" << alignment;
            EXPECT_TRUE(IsAligned(p, alignment)) << "size=" << size << " alignment=" << alignment;

            FillPattern(p, size, static_cast<std::uint32_t>(size));
            EXPECT_TRUE(CheckPattern(p, size, static_cast<std::uint32_t>(size)));
            this->Allocator().Deallocate(p);
        }
    }
}

// 同時に生きているブロックどうしは重ならない
TYPED_TEST_P(AllocatorConformanceTest, LiveBlocksDoNotOverlap)
{
    struct Block
    {
        void* ptr;
        std::size_t size;
    };
    std::vector<Block> blocks;

    for (std::uint32_t i = 0; i < 64; ++i)
    {
        const std::size_t size = 8 + (i * 37) % 200;
        void* p = this->Allocator().Allocate(size, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        FillPattern(p, size, i);
        blocks.push_back({p, size});
    }

    for (std::uint32_t i = 0; i < blocks.size(); ++i)
    {
        EXPECT_TRUE(CheckPattern(blocks[i].ptr, blocks[i].size, i)) << "block " << i << " が壊れています";
    }

    // 確保と逆の順番で解放する（スタックアロケータでも正しい順番）
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it)
    {
        this->Allocator().Deallocate(it->ptr);
    }
}

// nullptr の解放は何もしない
TYPED_TEST_P(AllocatorConformanceTest, DeallocateNullIsNoOp)
{
    this->Allocator().Deallocate(nullptr);

    void* p = this->Allocator().Allocate(16, kDefaultAlignment);
    EXPECT_NE(p, nullptr);
    this->Allocator().Deallocate(p);
}

// 確保と解放を何度繰り返しても、メモリが減っていかない（個別に解放できるアロケータのみ）
TYPED_TEST_P(AllocatorConformanceTest, RepeatedAllocateDeallocateDoesNotLeak)
{
    if constexpr (!TypeParam::kCanDeallocate)
    {
        GTEST_SKIP() << "個別の解放でメモリを再利用しないアロケータです";
    }
    else
    {
        for (int i = 0; i < 100'000; ++i)
        {
            void* p = this->Allocator().Allocate(64, kDefaultAlignment);
            ASSERT_NE(p, nullptr) << i << " 回目で失敗しました";
            this->Allocator().Deallocate(p);
        }
    }
}

// 容量を使い切ると nullptr を返す（クラッシュしない）
TYPED_TEST_P(AllocatorConformanceTest, ReturnsNullWhenExhausted)
{
    if constexpr (TypeParam::kCapacity == 0)
    {
        GTEST_SKIP() << "容量の上限がないアロケータです";
    }
    else
    {
        constexpr std::size_t kBlockSize = 1024;
        constexpr std::size_t kMaxAttempts = TypeParam::kCapacity / kBlockSize + 16;

        bool exhausted = false;
        for (std::size_t i = 0; i < kMaxAttempts; ++i)
        {
            if (this->Allocator().Allocate(kBlockSize, kDefaultAlignment) == nullptr)
            {
                exhausted = true;
                break;
            }
        }
        EXPECT_TRUE(exhausted);
        EXPECT_EQ(this->Allocator().Allocate(kBlockSize, kDefaultAlignment), nullptr);
    }
}

// Owns は自分が返したポインタにだけ true を返す（OwningAllocator のみ）
TYPED_TEST_P(AllocatorConformanceTest, OwnsOnlyItsOwnMemory)
{
    using A = std::remove_reference_t<decltype(this->Allocator())>;
    if constexpr (!OwningAllocator<A>)
    {
        GTEST_SKIP() << "Owns を持たないアロケータです";
    }
    else
    {
        void* p = this->Allocator().Allocate(32, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(this->Allocator().Owns(p));

        int local = 0;
        EXPECT_FALSE(this->Allocator().Owns(&local));
        this->Allocator().Deallocate(p);
    }
}

// Reset の後は、また確保できる（ResettableAllocator のみ）
TYPED_TEST_P(AllocatorConformanceTest, CanAllocateAfterReset)
{
    using A = std::remove_reference_t<decltype(this->Allocator())>;
    if constexpr (!ResettableAllocator<A>)
    {
        GTEST_SKIP() << "Reset を持たないアロケータです";
    }
    else
    {
        for (int i = 0; i < 100; ++i)
        {
            ASSERT_NE(this->Allocator().Allocate(64, kDefaultAlignment), nullptr);
        }
        this->Allocator().Reset();

        void* p = this->Allocator().Allocate(64, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        FillPattern(p, 64, 1);
        EXPECT_TRUE(CheckPattern(p, 64, 1));
    }
}

REGISTER_TYPED_TEST_SUITE_P(AllocatorConformanceTest,
                            ReturnsAlignedWritableMemory,
                            LiveBlocksDoNotOverlap,
                            DeallocateNullIsNoOp,
                            RepeatedAllocateDeallocateDoesNotLeak,
                            ReturnsNullWhenExhausted,
                            OwnsOnlyItsOwnMemory,
                            CanAllocateAfterReset);

} // namespace gmem::test
```


`TestUtil.h` には、テストで使う道具をまとめました。

`FillPattern` / `CheckPattern` は、ブロックの中身に、ブロックごとに違う模様を書き込み、後で確かめる関数です。アロケータのバグで最も多いのは、2つのブロックが重なっている、またはアロケータが自分の管理情報をブロックの中に書いて利用者のデータを壊している、というものです。どちらも、全ブロックに模様を書いてから確かめれば見つかります。

`ScopedAssertCatcher` は、生きている間だけアサートのハンドラを差し替え、失敗の回数を数える RAII クラスです。[第4章](chapter04.md)の `AssertTest` フィクスチャと同じことを、テストの中の好きな範囲で行えます。

`AllocatorConformance.h` の共通テストは、第4章で決めた契約をそのままテストにしたものです。

| テスト | 確かめる契約 |
|---|---|
| `ReturnsAlignedWritableMemory` | 1 〜 `kMaxAlignment` のすべてのアライメントで、そろったアドレスを返し、要求した大きさだけ書き込める |
| `LiveBlocksDoNotOverlap` | 同時に生きている 64 個のブロックが重ならない |
| `DeallocateNullIsNoOp` | `Deallocate(nullptr)` は何もしない |
| `RepeatedAllocateDeallocateDoesNotLeak` | 確保と解放を 10 万回繰り返しても失敗しない（解放したメモリが再利用される） |
| `ReturnsNullWhenExhausted` | 容量を使い切ると、クラッシュせずに `nullptr` を返す |
| `OwnsOnlyItsOwnMemory` | `Owns` は自分のメモリにだけ `true` を返す |
| `CanAllocateAfterReset` | `Reset` の後に再び確保できる |

アロケータの性質によってテストできない項目は、`if constexpr` で判定して `GTEST_SKIP()` で飛ばします。`if constexpr` の条件が偽の側のコードは実体化されないので、`Owns` を持たないアロケータでも `this->Allocator().Owns(p)` と書いたコードがコンパイルエラーになりません。

`LiveBlocksDoNotOverlap` で、確保と逆の順番で解放しているのは、[第8章](chapter08.md)のスタックアロケータのように、LIFO の順番でしか解放できないアロケータにも同じテストを使えるようにするためです。

型パラメータ化テストの中では、フィクスチャのメンバを `this->` 付きで呼ぶ必要があります。フィクスチャがテンプレートなので、`this->` がないとコンパイラが名前を見つけられないからです（依存名の規則）。

### `MallocAllocator` で実体化する

**`Tests/MallocAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"

#include "gmem/MallocAllocator.h"

#include <gtest/gtest.h>

static_assert(gmem::Allocator<gmem::MallocAllocator>);

namespace {

// 共通テストのための MallocAllocator の環境
struct MallocEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 0; // 上限なし

    gmem::MallocAllocator& Get()
    {
        return allocator;
    }

    gmem::MallocAllocator allocator;
};

} // namespace

// 実体化は、テストを登録した名前空間の中で行う決まり
namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Malloc, AllocatorConformanceTest, ::testing::Types<MallocEnv>);
} // namespace gmem::test

TEST(MallocAllocatorTest, ZeroSizeReturnsNull)
{
    gmem::MallocAllocator allocator;
    EXPECT_EQ(allocator.Allocate(0), nullptr);
}
```


`INSTANTIATE_TYPED_TEST_SUITE_P` は、`REGISTER_TYPED_TEST_SUITE_P` と同じ名前空間の中で書く必要があります。マクロの中で、テストスイートの名前に文字をつなげて内部の名前を作っているため、`gmem::test::AllocatorConformanceTest` のような修飾付きの名前を渡せないからです。

実行すると、テストの名前は `Malloc/AllocatorConformanceTest/0.ReturnsAlignedWritableMemory` のようになります。`Malloc` は実体化のときに付けた接頭辞、`0` は型のリストの何番目の型かを表します。

```text
[ RUN      ] Malloc/AllocatorConformanceTest/0.ReturnsAlignedWritableMemory
[       OK ] Malloc/AllocatorConformanceTest/0.ReturnsAlignedWritableMemory (0 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.LiveBlocksDoNotOverlap
[       OK ] Malloc/AllocatorConformanceTest/0.LiveBlocksDoNotOverlap (0 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.DeallocateNullIsNoOp
[       OK ] Malloc/AllocatorConformanceTest/0.DeallocateNullIsNoOp (0 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.RepeatedAllocateDeallocateDoesNotLeak
[       OK ] Malloc/AllocatorConformanceTest/0.RepeatedAllocateDeallocateDoesNotLeak (16 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.ReturnsNullWhenExhausted
[  SKIPPED ] Malloc/AllocatorConformanceTest/0.ReturnsNullWhenExhausted (0 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.OwnsOnlyItsOwnMemory
[  SKIPPED ] Malloc/AllocatorConformanceTest/0.OwnsOnlyItsOwnMemory (0 ms)
[ RUN      ] Malloc/AllocatorConformanceTest/0.CanAllocateAfterReset
[  SKIPPED ] Malloc/AllocatorConformanceTest/0.CanAllocateAfterReset (0 ms)
```

`MallocAllocator` は容量の上限がなく、`Owns` も `Reset` も持たないので、3つのテストが飛ばされます。

## 6.4 Death Test によるアサーション検証

### Death Test とは

アロケータの使い方の誤り（二重解放、不正なアライメントなど）は、アサートでプログラムを止めて知らせます。「誤った使い方をしたら、ちゃんと止まる」ことも、テストで確かめるべき性質です。しかし、テストの中でプログラムが止まると、テストの実行そのものが終わってしまいます。

GoogleTest の **Death Test** は、この問題を解決します。

```cpp
EXPECT_DEATH(文, 正規表現);
```

`EXPECT_DEATH` は、文を**子プロセス**の中で実行します。子プロセスが異常終了し、かつ標準エラー出力が正規表現に一致すれば成功です。親プロセス（テストの本体）は影響を受けません。Windows では、子プロセスはテストの実行ファイルをもう一度起動して作られ、指定された Death Test だけを実行します。

[第5章](chapter05.md)のガードページのテストでも Death Test を使いました。アクセス違反のような OS レベルの異常終了も、Death Test で確かめられます。

### テストの `main` の変更

Death Test を Windows で安定して動かすために、テストの `main` に1行追加します。

**`Tests/main.cpp`**（変更）

```diff
@@ -1,7 +1,13 @@
 #include <gtest/gtest.h>
 
+#include <cstdlib>
+
 int main(int argc, char** argv)
 {
+    // abort() が呼ばれたときに、デバッグ版 CRT がダイアログを出したり
+    // エラー報告を送ったりしないようにする。Death Test の子プロセスが止まらなくなるのを防ぐ。
+    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
+
     ::testing::InitGoogleTest(&argc, argv);
     return RUN_ALL_TESTS();
 }
```


デバッグ版の CRT は、`abort()` が呼ばれると「abort() has been called」というダイアログを表示します。Death Test の子プロセスでダイアログが出ると、誰も閉じないので子プロセスが止まらず、テストが終わらなくなります。`_set_abort_behavior` で、メッセージの表示とエラー報告をやめさせています。

### Death Test を書く

**`Tests/DeathTests.cpp`**（新規）

```cpp
// アサートが失敗してプログラムが止まること（Death Test）の確認。
// Death Test は文を子プロセスで実行し、子プロセスが異常終了することと、
// 標準エラー出力が正規表現に一致することを確かめる。

#include "TestUtil.h"

#include "gmem/Alignment.h"
#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <gtest/gtest.h>

using namespace gmem::literals;

// 慣習として、Death Test のテストスイート名は "DeathTest" で終える。
// GoogleTest は、名前が DeathTest で終わるスイートを他のテストより先に実行する。

TEST(AssertDeathTest, FailedAssertAbortsWithMessage)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH(GMEM_ASSERT(1 + 1 == 3, "custom message"), "1 \\+ 1 == 3");
    EXPECT_DEATH(GMEM_ASSERT(false, "custom message"), "custom message");
}

TEST(AssertDeathTest, AlignUpWithNonPowerOfTwo)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH((void)gmem::AlignUp(std::size_t{100}, 3), "IsPowerOfTwo\\(alignment\\)");
}

TEST(AssertDeathTest, UnreachableAborts)
{
    // GMEM_UNREACHABLE はアサートが無効でも未定義動作になるので、有効なときだけ確かめる
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH(GMEM_UNREACHABLE(), "");
}

TEST(VirtualMemoryDeathTest, DecommitOutOfRange)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    auto memory = gmem::VirtualMemory::Reserve(64_KiB);
    ASSERT_TRUE(memory.has_value());
    EXPECT_DEATH(memory->Decommit(0, 128_KiB), "Decommit");
}

TEST(VirtualMemoryDeathTest, AccessToReservedPageCrashes)
{
    // アサートではなく、OS のアクセス違反で止まる。すべての構成で確かめられる
    auto memory = gmem::VirtualMemory::Reserve(64_KiB);
    ASSERT_TRUE(memory.has_value());
    volatile std::byte* p = memory->Base();
    EXPECT_DEATH(*p = std::byte{1}, "");
}

//------------------------------------------------------------------------------
// ScopedAssertCatcher を使うと、プロセスを止めずにアサートの失敗を数えられる
//------------------------------------------------------------------------------

TEST(ScopedAssertCatcherTest, CountsFailures)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;

    GMEM_ASSERT(true);
    EXPECT_EQ(catcher.Count(), 0);

    [[maybe_unused]] const auto aligned = gmem::AlignUp(std::size_t{100}, 3);
    EXPECT_EQ(catcher.Count(), 1);
}
```


ポイントは次のとおりです。

- **スイート名は `DeathTest` で終える。** GoogleTest は、名前が `DeathTest` で終わるテストスイートを他より先に実行します。Death Test はプロセスを複製するので、他のテストがスレッドを作る前に実行するほうが安全だからです。
- **正規表現でメッセージを確かめる。** 標準のアサートハンドラは、失敗した式を標準エラー出力に書きます（[第4章](chapter04.md)）。`"IsPowerOfTwo\\(alignment\\)"` のように、どのアサートで止まったかまで確かめられます。正規表現の中の `(` と `+` はエスケープが必要です。Windows 版の GoogleTest の正規表現は機能が限られた簡易版なので、複雑なパターンは避け、ASCII の文字列で確かめるのが無難です。
- **アサートが無効な構成では飛ばす。** Release 構成ではアサートが何もしないので、止まらずに Death Test が失敗します。`TestUtil.h` の `GMEM_SKIP_IF_ASSERTS_DISABLED()` で飛ばします。一方、`AccessToReservedPageCrashes` は OS のアクセス違反で止まるので、すべての構成でテストできます。

`ScopedAssertCatcherTest` は Death Test ではありませんが、比較のために同じファイルに置きました。プロセスを止めずにアサートの失敗を数える方法と、プロセスが止まることを確かめる方法の、両方を使い分けられるようにしておきます。

プロジェクトに追加します。

**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -39,18 +39,24 @@
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
+    <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="main.cpp" />
+    <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
+  <ItemGroup>
+    <ClInclude Include="AllocatorConformance.h" />
+    <ClInclude Include="TestUtil.h" />
+  </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
     </ProjectReference>
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
```


### AddressSanitizer でテストする

[第2章](chapter02.md)で用意した AddressSanitizer でも、テストを実行しておきましょう。

```powershell
msbuild Allocators.slnx -m -p:Configuration=Debug -p:Platform=x64 -p:GmemAsan=true
```

ASan を有効にした実行ファイルは、ASan のランタイム DLL（`clang_rt.asan_dynamic-x86_64.dll`）を必要とします。このとき、**ビルドに使ったコンパイラと同じバージョンの DLL** を使う必要があります。Visual Studio に複数のバージョンのビルドツールが入っていると、PATH の上で先に見つかった別のバージョンの DLL が読み込まれ、`STATUS_ENTRYPOINT_NOT_FOUND`（終了コード `-1073741511`）で起動に失敗することがあります。開発者用 PowerShell から実行すれば、既定のビルドツールの DLL が PATH に入っているので問題ありません。

## 6.5 Google Benchmark の基本

### 計測のループ

Google Benchmark のベンチマークは、`benchmark::State&` を受け取る関数です。

```cpp
static void BM_Something(benchmark::State& state)
{
    // 準備（計測しない）
    for (auto _ : state)
    {
        // 計測する処理
    }
    // 後片付け（計測しない）
}
BENCHMARK(BM_Something);
```

ループの回数はライブラリが自動で決めます。最初は少ない回数で実行し、計測時間が十分に長くなる（既定では 0.5 秒程度）まで回数を増やしていきます。結果に表示される `Iterations` が最終的な回数、`Time` と `CPU` は1回あたりの経過時間と CPU 時間です。

### 最適化との戦い

ベンチマークで最も注意すべきなのは、**コンパイラの最適化で、測りたい処理が消えてしまう**ことです。たとえば、次のコードは何も測っていない可能性があります。

```cpp
for (auto _ : state)
{
    void* p = allocator.Allocate(64);
    allocator.Deallocate(p);
}
```

アロケータの関数がインライン展開されると、コンパイラは「確保して、何もせず、すぐに解放している」ことに気づき、両方をまとめて消してしまうことがあります。リニアアロケータのように単純なアロケータほど、この危険が高くなります。

Google Benchmark には、これを防ぐ2つの関数があります。

| 関数 | 効果 |
|---|---|
| `benchmark::DoNotOptimize(value)` | `value` が使われたとコンパイラに思わせる。`value` を計算する処理が消されない |
| `benchmark::ClobberMemory()` | メモリのすべてが読み書きされたとコンパイラに思わせる。それまでのメモリへの書き込みが消されない |

確保したポインタを `DoNotOptimize` に渡せば、確保の処理は消されません。メモリに書き込む処理を測るときは、書き込みの後に `ClobberMemory` を呼びます（[第3章](chapter03.md)の学習ベンチマークで使いました）。

### 引数とテンプレート

| 書き方 | 意味 |
|---|---|
| `->Arg(1000)` | `state.range(0)` に 1000 を渡す |
| `->Range(16, 4096)` | 16 から 4096 まで、8 倍ずつ（`RangeMultiplier` で変更可） |
| `->Unit(benchmark::kMicrosecond)` | 結果の単位 |
| `BENCHMARK_TEMPLATE(BM_Func, T)` | テンプレート関数 `BM_Func<T>` を登録する |
| `state.SetItemsProcessed(n)` | 処理した件数を記録し、1秒あたりの件数（`items_per_second`）を表示する |
| `state.PauseTiming()` / `ResumeTiming()` | 計測を一時停止する。それ自体にコストがあるので、ループの中で多用しない |

## 6.6 実際のゲームに近いアロケーションパターンの作り方

### なぜパターンが必要か

[第2章](chapter02.md)の `BM_MallocFree` は、同じ大きさの確保と解放を交互に繰り返すだけでした。これは汎用アロケータにとって**最も有利な**パターンです。直前に解放したブロックがすぐに再利用されるので、キャッシュにも載っていて、空きブロックを探す必要もありません。

実際のゲームでは、さまざまな大きさの確保が入り混じり、解放の順番もばらばらです。アロケータの本当の実力は、こうした厳しいパターンで分かります。

### トレースを作る

確保と解放の操作の並びを**トレース**と呼びます。実際のゲームの確保を記録したトレースを使うのが理想ですが、ここでは乱数で「ゲームらしい」トレースを作ります。

**`Benchmarks/AllocationTrace.h`**（新規）

```cpp
#pragma once

// ゲームらしい確保と解放の並び（トレース）を作る。
// 乱数のシードを固定するので、何度実行しても同じトレースになる。

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace gmem::bench {

struct AllocationOp
{
    enum class Kind : std::uint8_t
    {
        Allocate,
        Deallocate,
    };

    Kind kind;
    std::uint32_t slot; // どのブロックか（0 〜 maxLive - 1）
    std::uint32_t size; // Allocate のときの大きさ
};

struct TraceDesc
{
    std::size_t operationCount = 100'000; // 確保と解放の合計回数（最後の後片付けを除く）
    std::size_t maxLive = 4096;           // 同時に生きているブロックの最大数
    std::uint32_t seed = 12345;
};

// ゲームでよく見られる大きさの分布：小さいものが大半で、ときどき大きいものが混ざる
inline std::uint32_t SampleGameLikeSize(std::mt19937& rng)
{
    const auto pick = std::uniform_int_distribution<int>(0, 99)(rng);
    auto between = [&rng](std::uint32_t low, std::uint32_t high) {
        return std::uniform_int_distribution<std::uint32_t>(low, high)(rng);
    };

    if (pick < 60)
    {
        return between(16, 64); // 60%：小さな構造体、ノード、文字列
    }
    if (pick < 90)
    {
        return between(65, 512); // 30%：コンポーネント、小さな配列
    }
    if (pick < 99)
    {
        return between(513, 4096); // 9%：バッファ、中くらいの配列
    }
    return between(4097, 65536); // 1%：大きな配列、一時的な作業領域
}

// 確保と解放がランダムに入り混じったトレースを作る。
// 最後に、生き残っているブロックをすべて解放する操作を付け加える。
inline std::vector<AllocationOp> MakeGameLikeTrace(const TraceDesc& desc = {})
{
    std::mt19937 rng(desc.seed);
    std::vector<AllocationOp> ops;
    ops.reserve(desc.operationCount + desc.maxLive);

    std::vector<std::uint32_t> freeSlots;
    std::vector<std::uint32_t> liveSlots;
    for (std::uint32_t slot = static_cast<std::uint32_t>(desc.maxLive); slot > 0; --slot)
    {
        freeSlots.push_back(slot - 1);
    }

    for (std::size_t i = 0; i < desc.operationCount; ++i)
    {
        // 生きているブロックが少ないうちは確保を多めにし、上限に近づくと解放だけにする
        const bool allocate = liveSlots.empty() ||
                              (!freeSlots.empty() && std::uniform_int_distribution<int>(0, 99)(rng) < 55);
        if (allocate)
        {
            const std::uint32_t slot = freeSlots.back();
            freeSlots.pop_back();
            liveSlots.push_back(slot);
            ops.push_back({AllocationOp::Kind::Allocate, slot, SampleGameLikeSize(rng)});
        }
        else
        {
            // 生きているブロックからランダムに選んで解放する（解放の順番はばらばら）
            const auto index = std::uniform_int_distribution<std::size_t>(0, liveSlots.size() - 1)(rng);
            const std::uint32_t slot = liveSlots[index];
            liveSlots[index] = liveSlots.back();
            liveSlots.pop_back();
            freeSlots.push_back(slot);
            ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
        }
    }

    for (const std::uint32_t slot : liveSlots)
    {
        ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
    }
    return ops;
}

// トレースの確保の大きさの合計（容量の見積もりに使う）
inline std::size_t TotalAllocatedBytes(const std::vector<AllocationOp>& ops)
{
    std::size_t total = 0;
    for (const AllocationOp& op : ops)
    {
        total += op.size;
    }
    return total;
}

} // namespace gmem::bench
```


トレースの特徴は次のとおりです。

- **大きさの分布：** 60% が 16〜64 バイト、30% が 65〜512 バイト、9% が 513〜4096 バイト、1% が 4KB〜64KB。ゲームの確保の大半は小さなオブジェクトで、ときどき大きなバッファが混ざる、という典型的な分布です
- **解放の順番：** 生きているブロックの中からランダムに選んで解放します。LIFO でも FIFO でもない、最も扱いにくい順番です
- **生きているブロックの数：** 最大 4096 個。確保を 55% の確率で選ぶので、生きているブロックはしだいに増えて上限付近で落ち着きます
- **再現性：** 乱数のシードを固定しているので、何度実行しても同じトレースになります。比較するアロケータの間で、まったく同じ操作の並びを使えます

トレースはベンチマークの計測の外で一度だけ作り、計測中は再生するだけにします。乱数の生成やベクタの操作の時間が、アロケータの時間に混ざらないようにするためです。

### 共通ベンチマーク

テストと同じく、ベンチマークも環境クラスを型パラメータにして共通化します。

**`Benchmarks/AllocatorBenchmarks.h`**（新規）

```cpp
#pragma once

//------------------------------------------------------------------------------
// どのアロケータにも使える、共通のベンチマーク。
//
// 使い方：アロケータごとに「環境」クラスを作り、マクロで登録する。
//
//   struct LinearEnv
//   {
//       LinearEnv();                  // アロケータを準備する（計測には含まれない）
//       gmem::LinearAllocator& Get(); // 測るアロケータを返す
//   };
//
//   GMEM_ALLOCATOR_BENCHMARKS(LinearEnv);
//
// ResettableAllocator（リニアなど）は、各繰り返しの最後に Reset する。Reset の時間も計測に含む。
//------------------------------------------------------------------------------

#include "AllocationTrace.h"

#include "gmem/Allocator.h"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gmem::bench {

// 個別に解放できないアロケータは、繰り返しの区切りで Reset する
template <class A>
void ResetIfPossible(A& allocator) noexcept
{
    if constexpr (ResettableAllocator<A>)
    {
        allocator.Reset();
    }
}

// 同じ大きさの確保と解放を1回ずつ繰り返す。最も単純で、アロケータにとって最も有利なパターン
template <class Env>
void BM_AllocDealloc(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto size = static_cast<std::size_t>(state.range(0));

    for (auto _ : state)
    {
        void* p = allocator.Allocate(size, kDefaultAlignment);
        benchmark::DoNotOptimize(p);
        allocator.Deallocate(p);
        ResetIfPossible(allocator);
    }
    state.SetItemsProcessed(state.iterations());
}

// count 個を続けて確保し、確保と逆の順番（LIFO）で解放する。スタック的な使い方
template <class Env>
void BM_Batch_LIFO(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto count = static_cast<std::size_t>(state.range(0));
    std::vector<void*> blocks(count);

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            blocks[i] = allocator.Allocate(64, kDefaultAlignment);
        }
        benchmark::DoNotOptimize(blocks.data());
        for (std::size_t i = count; i > 0; --i)
        {
            allocator.Deallocate(blocks[i - 1]);
        }
        ResetIfPossible(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}

// count 個を続けて確保し、確保と同じ順番（FIFO）で解放する。キュー的な使い方
template <class Env>
void BM_Batch_FIFO(benchmark::State& state)
{
    Env env;
    auto& allocator = env.Get();
    const auto count = static_cast<std::size_t>(state.range(0));
    std::vector<void*> blocks(count);

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            blocks[i] = allocator.Allocate(64, kDefaultAlignment);
        }
        benchmark::DoNotOptimize(blocks.data());
        for (std::size_t i = 0; i < count; ++i)
        {
            allocator.Deallocate(blocks[i]);
        }
        ResetIfPossible(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(count));
}

// ゲームらしいトレース（大きさも解放の順番もばらばら）を再生する
template <class Env>
void BM_GameLikeTrace(benchmark::State& state)
{
    static const std::vector<AllocationOp> trace = MakeGameLikeTrace();

    Env env;
    auto& allocator = env.Get();
    std::vector<void*> slots(TraceDesc{}.maxLive, nullptr);

    for (auto _ : state)
    {
        for (const AllocationOp& op : trace)
        {
            if (op.kind == AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = allocator.Allocate(op.size, kDefaultAlignment);
            }
            else
            {
                allocator.Deallocate(slots[op.slot]);
            }
        }
        benchmark::DoNotOptimize(slots.data());
        ResetIfPossible(allocator);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(trace.size()));
}

} // namespace gmem::bench

// 共通ベンチマークをまとめて登録する。
// BENCHMARK_TEMPLATE は関数名をトークンとして連結するので、名前空間付きの名前を渡せない。
// そこで using 宣言で関数名を持ち込んでから登録する。
#define GMEM_ALLOCATOR_BENCHMARKS(Env)                                             \
    using ::gmem::bench::BM_AllocDealloc;                                          \
    using ::gmem::bench::BM_Batch_LIFO;                                            \
    using ::gmem::bench::BM_Batch_FIFO;                                            \
    using ::gmem::bench::BM_GameLikeTrace;                                         \
    BENCHMARK_TEMPLATE(BM_AllocDealloc, Env)->RangeMultiplier(4)->Range(16, 4096); \
    BENCHMARK_TEMPLATE(BM_Batch_LIFO, Env)->Arg(1000);                             \
    BENCHMARK_TEMPLATE(BM_Batch_FIFO, Env)->Arg(1000);                             \
    BENCHMARK_TEMPLATE(BM_GameLikeTrace, Env)->Unit(benchmark::kMicrosecond)
```


4種類のベンチマークを用意しました。

| ベンチマーク | パターン | 何が分かるか |
|---|---|---|
| `BM_AllocDealloc` | 同じ大きさの確保と解放を1回ずつ | 最良の場合の速さ |
| `BM_Batch_LIFO` | 1000 個を確保し、逆順に解放 | スタック的な使い方での速さ |
| `BM_Batch_FIFO` | 1000 個を確保し、同じ順に解放 | キュー的な使い方での速さ |
| `BM_GameLikeTrace` | ゲームらしいトレースを再生 | 現実的な使い方での速さ |

リニアアロケータのように個別に解放できないアロケータは、繰り返しの最後に `Reset` します。`ResetIfPossible` 関数は、`ResettableAllocator` concept で `Reset` を持っているかを判定し、持っていれば呼びます。

`GMEM_ALLOCATOR_BENCHMARKS` マクロで、4つのベンチマークをまとめて登録します。`BENCHMARK_TEMPLATE` マクロは、関数の名前に文字をつなげて内部の変数名を作るので、`::gmem::bench::BM_AllocDealloc` のような名前空間付きの名前を渡せません。そこで、`using` 宣言で関数の名前を持ち込んでから登録しています。名前空間のスコープでは、同じ `using` 宣言を何度書いてもエラーにならないので、このマクロを1つのファイルで何度使っても問題ありません。

### `main` にビルド構成を記録する

ベンチマークの結果には、どの構成で測ったかを必ず残しておきます。Debug 構成で測った値を、うっかり比較に使ってしまう事故を防ぐためです。

**`Benchmarks/main.cpp`**（変更）

```diff
@@ -1,13 +1,41 @@
+#include "gmem/Config.h"
+
 #include <benchmark/benchmark.h>
 
+#include <cstdio>
+
+namespace {
+
+constexpr const char* BuildConfigName()
+{
+#if GMEM_CONFIG_RELEASE
+    return "Release";
+#elif GMEM_CONFIG_PROFILE
+    return "Profile";
+#else
+    return "Debug";
+#endif
+}
+
+} // namespace
+
 int main(int argc, char** argv)
 {
     benchmark::Initialize(&argc, argv);
     if (benchmark::ReportUnrecognizedArguments(argc, argv))
     {
         return 1;
     }
+
+    // 結果の先頭（コンテキスト）にビルド構成を記録する。JSON で保存したときにも残る
+    benchmark::AddCustomContext("gmem_config", BuildConfigName());
+
+#if !GMEM_CONFIG_RELEASE
+    std::fprintf(stderr, "警告: %s 構成で実行しています。ベンチマークは Release 構成で測ってください。\n",
+                 BuildConfigName());
+#endif
+
     benchmark::RunSpecifiedBenchmarks();
     benchmark::Shutdown();
     return 0;
 }
```


`benchmark::AddCustomContext` で記録した値は、結果の先頭（コンテキスト）に表示され、`--benchmark_out=result.json` で JSON に保存したときにも残ります。Release 以外の構成では、警告も表示します。

プロジェクトに追加します。

**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -38,16 +38,20 @@
       <SubSystem>Console</SubSystem>
       <!-- Google Benchmark が使う Windows のライブラリ -->
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
+    <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
-    <ClCompile Include="BaselineBenchmarks.cpp" />
+  </ItemGroup>
+  <ItemGroup>
+    <ClInclude Include="AllocationTrace.h" />
+    <ClInclude Include="AllocatorBenchmarks.h" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
     </ProjectReference>
   </ItemGroup>
```


## 6.7 ベースライン（`malloc` / `new`）との比較

[第2章](chapter02.md)で作った `BaselineBenchmarks.cpp` に、`new` / `delete` と、`MallocAllocator` の共通ベンチマークを追加します。

**`Benchmarks/BaselineBenchmarks.cpp`**（変更）

```diff
@@ -1,6 +1,10 @@
+#include "AllocatorBenchmarks.h"
+
+#include "gmem/MallocAllocator.h"
+
 #include <benchmark/benchmark.h>
 
 #include <cstdlib>
 
 // 比較の基準（ベースライン）として、malloc / free の速さを測る。
 static void BM_MallocFree(benchmark::State& state)
@@ -11,6 +15,36 @@ static void BM_MallocFree(benchmark::State& state)
         void* p = std::malloc(size);
         benchmark::DoNotOptimize(p);
         std::free(p);
     }
 }
 BENCHMARK(BM_MallocFree)->RangeMultiplier(4)->Range(16, 4096);
+
+// new / delete も測っておく。MSVC の operator new は内部で malloc を呼ぶ
+static void BM_NewDelete(benchmark::State& state)
+{
+    const auto size = static_cast<std::size_t>(state.range(0));
+    for (auto _ : state)
+    {
+        auto* p = new std::byte[size];
+        benchmark::DoNotOptimize(p);
+        delete[] p;
+    }
+}
+BENCHMARK(BM_NewDelete)->RangeMultiplier(4)->Range(16, 4096);
+
+namespace {
+
+// 共通ベンチマークのための MallocAllocator の環境
+struct MallocEnv
+{
+    gmem::MallocAllocator& Get()
+    {
+        return allocator;
+    }
+
+    gmem::MallocAllocator allocator;
+};
+
+} // namespace
+
+GMEM_ALLOCATOR_BENCHMARKS(MallocEnv);
```


Release 構成で、ベースラインのベンチマークだけを実行します。後述する理由で、5回繰り返して統計だけを表示します。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="Malloc|NewDelete" --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```

中央値（`_median`）だけを抜き出した結果です。

```text
BM_MallocFree/16_median                      22.8 ns         22.9 ns            5
BM_MallocFree/64_median                      51.1 ns         46.3 ns            5
BM_MallocFree/256_median                     51.3 ns         45.3 ns            5
BM_MallocFree/1024_median                    50.8 ns         50.8 ns            5
BM_MallocFree/4096_median                    51.0 ns         46.5 ns            5
BM_NewDelete/16_median                       50.9 ns         43.9 ns            5
BM_NewDelete/64_median                       49.9 ns         46.5 ns            5
BM_NewDelete/256_median                      50.1 ns         46.5 ns            5
BM_NewDelete/1024_median                     50.5 ns         44.9 ns            5
BM_NewDelete/4096_median                     51.6 ns         47.4 ns            5
BM_AllocDealloc<MallocEnv>/16_median         53.1 ns         48.7 ns            5 items_per_second=20.5534M/s
BM_AllocDealloc<MallocEnv>/64_median         52.5 ns         50.0 ns            5 items_per_second=20M/s
BM_AllocDealloc<MallocEnv>/256_median        53.9 ns         50.2 ns            5 items_per_second=19.9111M/s
BM_AllocDealloc<MallocEnv>/1024_median       54.4 ns         50.2 ns            5 items_per_second=19.9111M/s
BM_AllocDealloc<MallocEnv>/4096_median       55.2 ns         50.0 ns            5 items_per_second=20M/s
BM_Batch_LIFO<MallocEnv>/1000_median        59358 ns        53125 ns            5 items_per_second=18.8235M/s
BM_Batch_FIFO<MallocEnv>/1000_median        62250 ns        59291 ns            5 items_per_second=16.8659M/s
BM_GameLikeTrace<MallocEnv>_median           6190 us         5208 us            5 items_per_second=19.9853M/s
```

`BM_GameLikeTrace` の約 10 万回の操作に約 5〜6ms かかっています。1回の操作あたり約 50ns です。この値が、第2部以降のアロケータの比較の基準になります。1フレーム 16.6ms のうち、1万回の確保と解放だけで 0.5ms を使う計算です。

## 6.8 正しい計測のための注意点

### 値が揺れることを前提にする

上の結果で、`BM_MallocFree/16` の中央値は 22.8ns ですが、他の大きさは約 51ns です。[第2章](chapter02.md)で同じベンチマークを実行したときは、すべての大きさで約 23ns でした。統計を表示させると、ばらつきの大きさが分かります。

```text
BM_MallocFree/16_mean                    27.2 ns         26.4 ns            5
BM_MallocFree/16_median                  22.4 ns         22.0 ns            5
BM_MallocFree/16_stddev                  10.9 ns         10.1 ns            5
BM_MallocFree/16_cv                     40.14 %         38.39 %             5
```

`cv`（変動係数＝標準偏差÷平均）が 40% もあります。5回の繰り返しの中に、約 22ns の回と約 50ns の回が混ざっていたのです。汎用アロケータの速さは、そのときのヒープの内部状態（どのサイズの空きブロックがどこにあるか、どの高速化の仕組みが有効になっているか）に左右されます。同じプロセスの中で先に実行された他のベンチマークが、ヒープの状態を変えることもあります。これ自体が、[第1章](chapter01.md)で述べた「汎用アロケータの実行時間は予測しにくい」ことの実例になっています。

ベンチマークの値は1回の実行で決めつけず、次のようにして確かめます。

- `--benchmark_repetitions=N` で複数回実行し、平均値ではなく**中央値**を見る。外れ値の影響を受けにくい
- `cv` が大きい（目安として 5% 以上）結果は、そのまま比較に使わない。原因を考えるか、測り直す
- 比較したいベンチマークは、`--benchmark_filter` で同じ実行の中に並べて測る

### 環境を整える

| 項目 | 理由 |
|---|---|
| **Release 構成で測る** | Debug では最適化がなく、値に意味がない。本書の `main` は Release 以外で警告を出す |
| **電源設定を「高パフォーマンス」にする** | 省電力の設定では CPU のクロックが上下し、値が揺れる |
| **他のアプリケーションを閉じる** | ブラウザやビルドなど、CPU とキャッシュを奪うものを止める |
| **ノート PC は AC 電源につなぐ** | バッテリー駆動ではクロックが下がる |
| **ウォームアップを考える** | 最初の数回はキャッシュやページが温まっていない。`--benchmark_min_warmup_time` でウォームアップの時間を指定できる |
| **CPU 時間と経過時間の差を見る** | `Time` が `CPU` よりずっと大きいなら、待ち（ページフォールト、他のプロセス）が起きている |

Google Benchmark は、CPU の周波数スケーリングが有効だと検出したときに `***WARNING*** CPU scaling is enabled` と表示します。この警告が出ている間は、値の揺れが大きくなることを覚えておきましょう。

### ベンチマークが測っていないもの

マイクロベンチマークは、アロケータの一面しか測っていません。特に次の点には注意が必要です。

- **確保した後のアクセスの速さ。** [第3章](chapter03.md)で見たように、メモリ上の並び方で処理の速さは何倍も変わります。確保が速くても、データが散らばるアロケータでは、ゲームの処理全体は遅くなることがあります
- **断片化。** 短いベンチマークでは断片化はほとんど進みません。長時間の振る舞いは[第29章](chapter29.md)で別に評価します
- **最悪の場合の時間。** ベンチマークが表示するのは平均です。ゲームで問題になるのは、まれに起きる長い待ちです。これも第29章で扱います

## まとめ

- 比較の基準として、CRT のヒープを包んだ `MallocAllocator` を作った
- 型パラメータ化テストで、すべてのアロケータが守る契約を共通テストにした。新しいアロケータは、環境クラスを書いて `INSTANTIATE_TYPED_TEST_SUITE_P` で登録するだけでテストできる
- Death Test で、誤った使い方をすると確実に止まることを確かめた。Windows では `_set_abort_behavior` でダイアログを抑える
- ゲームらしい確保のトレースと、4種類の共通ベンチマークを作った。`malloc` は1回の操作あたり約 50ns で、値は大きく揺れる
- ベンチマークは Release で、繰り返して中央値を見る。変動係数で結果の信頼性を確かめる

これで第1部は終わりです。土台がそろったので、第2部ではいよいよアロケータを作っていきます。最初は、最も単純で最も速いリニアアロケータです。
