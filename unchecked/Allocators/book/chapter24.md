# 第24章 標準ライブラリとの統合

[← 前章：マルチスレッドアロケータの検証](chapter23.md) ｜ [目次へ戻る](README.md) ｜ [次章：オブジェクト生成ヘルパとスコープ管理 →](chapter25.md)

第4部では、ここまで作ったアロケータを、ゲームエンジンで実際に使うための仕組みを整えます。最初は、標準ライブラリのコンテナとの統合です。

`std::vector` や `std::unordered_map` は、何も指定しなければ `new` / `delete` でメモリを確保します。せっかく用途ごとのアロケータを用意しても、コンテナがその外でメモリを確保していては意味がありません。本章では、本書のアロケータを標準ライブラリのコンテナから使う2つの方法――**`std::pmr`** と**標準のアロケータの要件**――を実装し、C++23 で追加された **`allocate_at_least`** にも対応します。

## 24.1 2つの方法

C++ の標準ライブラリには、コンテナにアロケータを渡す方法が2つあります。

| | 標準のアロケータ（`std::allocator` 型） | `std::pmr`（C++17） |
|---|---|---|
| 渡し方 | コンテナの**型**の一部にする：`std::vector<int, MyAllocator<int>>` | コンテナに**ポインタ**を渡す：`std::pmr::vector<int> v(&resource)` |
| 呼び出し | 直接（インライン展開できる） | 仮想関数（`memory_resource` の `do_allocate`） |
| アロケータの違うコンテナどうし | 型が違うので、代入や関数の引数で混ぜにくい | 型は同じなので、自由に混ぜられる |
| 入れ子のコンテナ | 自分で伝える必要がある | 自動で伝わる（uses-allocator 構築） |

[第4章](chapter04.md)の concept と `IAllocator` の関係と同じく、標準のアロケータは「速いが型が増える」、`std::pmr` は「仮想関数のコストがかかるが柔軟」というトレードオフです。両方を用意しておき、場面に応じて使い分けます。

## 24.2 `std::pmr::memory_resource` アダプタ

`std::pmr::memory_resource` は、3つの仮想関数を持つ抽象クラスです。

| 仮想関数 | 役割 |
|---|---|
| `do_allocate(bytes, alignment)` | 確保する。失敗したら**例外を投げる**（`nullptr` を返してはいけない） |
| `do_deallocate(ptr, bytes, alignment)` | 解放する。大きさとアライメントも渡される |
| `do_is_equal(other)` | 一方で確保したものを、もう一方で解放できるか |

本書のアロケータを包む `MemoryResourceAdapter` を作ります。

**`Allocators/include/gmem/StlAdapters.h`**（新規）

```cpp
#pragma once

#include "gmem/Allocator.h"

#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <type_traits>

namespace gmem {

//------------------------------------------------------------------------------
// 実際に使える大きさを答えられるアロケータ。
// UsableSize(size) は、size バイトを確保したときに実際に使えるバイト数（切り上げた後の大きさ）を返す
//------------------------------------------------------------------------------

template <class A>
concept ReportsUsableSize = Allocator<A> && requires(const A& allocator, std::size_t size) {
    { allocator.UsableSize(size) } noexcept -> std::same_as<std::size_t>;
};

//------------------------------------------------------------------------------
// MemoryResourceAdapter<A>
//   本書のアロケータを std::pmr::memory_resource として使えるようにする。
//   std::pmr::vector などの pmr のコンテナに渡せる。
//   pmr の規則では、確保に失敗したら例外を投げる必要がある。失敗したら upstream に頼み、
//   upstream も失敗したら std::bad_alloc を投げる（upstream の既定は null_memory_resource で、必ず投げる）。
//------------------------------------------------------------------------------

template <Allocator A>
class MemoryResourceAdapter final : public std::pmr::memory_resource
{
public:
    explicit MemoryResourceAdapter(A& allocator,
                                   std::pmr::memory_resource* upstream = std::pmr::null_memory_resource()) noexcept
        : m_allocator(&allocator), m_upstream(upstream)
    {
    }

    [[nodiscard]] A& Allocator() const noexcept
    {
        return *m_allocator;
    }

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        if (void* ptr = m_allocator->Allocate(bytes, alignment))
        {
            return ptr;
        }
        return m_upstream->allocate(bytes, alignment); // 失敗したら upstream に頼む（既定では bad_alloc）
    }

    void do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) override
    {
        if constexpr (OwningAllocator<A>)
        {
            if (!m_allocator->Owns(ptr))
            {
                m_upstream->deallocate(ptr, bytes, alignment); // upstream が確保したもの
                return;
            }
        }
        m_allocator->Deallocate(ptr);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override
    {
        return this == &other;
    }

    A* m_allocator;
    std::pmr::memory_resource* m_upstream;
};

//------------------------------------------------------------------------------
// StlAllocator<T, A>
//   本書のアロケータを、標準のアロケータの要件（Allocator requirements）に合わせる。
//   std::vector<T, StlAllocator<T, A>> のように、コンテナの型の一部として使う。
//   pmr と違って仮想関数を通らないので、確保の呼び出しはインライン展開できる。
//------------------------------------------------------------------------------

template <class T, Allocator A>
class StlAllocator
{
public:
    using value_type = T;

    // 同じアロケータを指していれば等しい。コンテナのムーブや swap で使われる
    using is_always_equal = std::false_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;

    explicit StlAllocator(A& allocator) noexcept : m_allocator(&allocator) {}

    // 別の型の StlAllocator からの変換（コンテナが内部のノードの型のアロケータを作るときに使う）
    template <class U>
    StlAllocator(const StlAllocator<U, A>& other) noexcept : m_allocator(&other.Allocator())
    {
    }

    [[nodiscard]] T* allocate(std::size_t count)
    {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
        {
            throw std::bad_array_new_length();
        }
        void* ptr = m_allocator->Allocate(count * sizeof(T), alignof(T));
        if (ptr == nullptr)
        {
            throw std::bad_alloc(); // 標準のアロケータの規則では、失敗は例外で知らせる
        }
        return static_cast<T*>(ptr);
    }

    // C++23：要求以上の数を確保し、実際に確保できた数を返す。
    // アロケータが実際に使える大きさを答えられるなら、その分だけ count を増やして返す
    [[nodiscard]] std::allocation_result<T*> allocate_at_least(std::size_t count)
    {
        T* ptr = allocate(count);
        if constexpr (ReportsUsableSize<A>)
        {
            return {ptr, m_allocator->UsableSize(count * sizeof(T)) / sizeof(T)};
        }
        else
        {
            return {ptr, count};
        }
    }

    void deallocate(T* ptr, std::size_t) noexcept
    {
        m_allocator->Deallocate(ptr);
    }

    [[nodiscard]] A& Allocator() const noexcept
    {
        return *m_allocator;
    }

    template <class U>
    friend bool operator==(const StlAllocator& lhs, const StlAllocator<U, A>& rhs) noexcept
    {
        return &lhs.Allocator() == &rhs.Allocator();
    }

private:
    A* m_allocator;
};

} // namespace gmem
```


`MemoryResourceAdapter` のポイントは、**失敗の扱い**です。本書のアロケータは失敗を `nullptr` で知らせますが、pmr の規則では例外を投げる必要があります。そこで、失敗したら **upstream**（上流の resource）に確保を頼みます。upstream の既定は `std::pmr::null_memory_resource()` で、これは必ず `std::bad_alloc` を投げます。upstream に別の resource を指定すれば、「フレームアロケータが尽きたら汎用ヒープから確保する」といった連鎖が作れます。

解放のときは、包んでいるアロケータが `Owns` を持っていれば、自分のものか upstream のものかを判断して、正しいほうに返します。

## 24.3 標準アロケータ要件を満たす `StlAllocator<T>`

標準のアロケータの要件（*Allocator requirements*）は、`value_type`、`allocate(n)`、`deallocate(p, n)`、等しさの比較、別の型のアロケータからの変換などを求めます。C++11 以降は `std::allocator_traits` が多くの既定値を補ってくれるので、最小限の実装は短く書けます。

**rebind（別の型への変換）。** `std::map<int, int, std::less<>, StlAllocator<std::pair<const int, int>, A>>` と書いても、`std::map` が実際に確保するのは `std::pair` ではなく、内部の**ノード**の型です。コンテナは `std::allocator_traits<Alloc>::rebind_alloc<Node>` でノードの型のアロケータを作り直します。そのために、`StlAllocator<U, A>` から `StlAllocator<T, A>` への変換コンストラクタが必要です。

**等しさ。** 2つのアロケータが等しいとは、「一方で確保したものを、もう一方で解放できる」ことです。同じアロケータのオブジェクトを指していれば等しい、としました。`is_always_equal` は `false_type` にしています（`std::allocator` のように、どのオブジェクトも等しい、とは言えないので）。

**伝播の方針。** `propagate_on_container_move_assignment` を `true_type` にすると、コンテナをムーブ代入したときに、アロケータもムーブ元から受け継ぎます。こうしないと、アロケータが違うコンテナにムーブ代入したときに、要素を1つずつムーブし直す（遅い）処理になります。

**例外。** 標準のアロケータも、失敗は `std::bad_alloc` で知らせる決まりです。また、`count * sizeof(T)` があふれる場合は `std::bad_array_new_length` を投げます。本書のアロケータの `noexcept` の方針とは違いますが、標準ライブラリとの境界では、標準ライブラリの規則に合わせます。

## 24.4 C++23 の `allocate_at_least` への対応

### 余った分も使わせる

[第15章](chapter15.md)のサイズクラスアロケータは、20 バイトの確保を 32 バイトのクラスに切り上げます。つまり、`int` 5 個分（20 バイト）を頼むと、実際には `int` 8 個分のメモリが返ってきています。しかし、コンテナはそれを知らないので、6 個目を追加するときに、また新しいメモリを確保し直してしまいます。

C++23 では、アロケータに `allocate_at_least(n)` という関数を用意できるようになりました（P0401）。「少なくとも `n` 個分を確保し、実際に確保できた個数を返す」関数で、戻り値は `std::allocation_result<T*>`（ポインタと個数の組）です。コンテナは、返された個数を容量として使えます。

### `UsableSize` と concept

`allocate_at_least` を実装するには、アロケータが「実際に使える大きさ」を答えられる必要があります。そこで、`UsableSize(size)` を持つアロケータを表す concept `ReportsUsableSize` を定義し、サイズクラスアロケータに `UsableSize` を追加しました。

**`Allocators/include/gmem/SizeClassAllocator.h`**（変更）

```diff
@@ -55,12 +55,23 @@ public:
 
     [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
     void Deallocate(void* ptr) noexcept;
 
     [[nodiscard]] bool Owns(const void* ptr) const noexcept;
 
+    // size バイトを（16 バイト以下のアライメントで）確保したときに、実際に使えるバイト数。
+    // 小さな確保はクラスの大きさに切り上げられるので、その分も使える（第24章の allocate_at_least で使う）
+    [[nodiscard]] std::size_t UsableSize(std::size_t size) const noexcept
+    {
+        if (size == 0 || size > kMaxSmallSize)
+        {
+            return size;
+        }
+        return kClassSizes[ClassIndexFor(size)];
+    }
+
     // クラスごとの使用状況
     struct ClassStats
     {
         std::uint32_t blockSize = 0;
         std::size_t usedBlocks = 0;
         std::size_t slabs = 0; // このクラスが使っているスラブの数
```


`StlAllocator::allocate_at_least` は、`if constexpr (ReportsUsableSize<A>)` で、アロケータが答えられる場合だけ、余った分を個数に加えます。答えられないアロケータでは、要求どおりの個数を返します。

### MSVC の `std::vector` は使ってくれる

`allocate_at_least` を定義しても、コンテナが使ってくれなければ意味がありません。テストの `VectorReserveUsesAllocateAtLeast` で確かめたところ、MSVC の `std::vector` は C++23 のモードで `allocate_at_least` を使い、`reserve(5)` の後の容量が 8 になりました。余った 3 個分を、追加の確保なしで使えます。

## 24.5 コンテナごとの注意点

| コンテナ | 確保のパターン | 合うアロケータ |
|---|---|---|
| `vector`、`string` | 大きくなるたびに、大きな配列を確保し直して古い配列を捨てる | 汎用（TLSF、サイズクラス）。リニアアロケータでは古い配列が解放されず、合計で最終サイズの約 2 倍のメモリを使う。`reserve` で最初に確保すれば無駄はない |
| `map`、`set`、`list` | 要素ごとにノードを1つ確保・解放する | プール、サイズクラス |
| `unordered_map` | ノードに加えて、バケットの配列を確保し直す | サイズクラス |
| 一時的なコンテナ全般 | フレームの中で作って捨てる | リニア、フレーム（デストラクタの解放は何もしないので速い） |

**リニアアロケータと `vector` の組み合わせ**には注意が必要です。`vector` は大きくなるたびに古い配列を `deallocate` しますが、リニアアロケータは何もしないので、古い配列はフレームの終わりまで残ります。テストの `PmrVectorUsesLinearAllocator` でも、要素 1000 個（4KB）に対して、それ以上のメモリが使われていることを確かめています。要素の数が分かっていれば、`reserve` で一度に確保しましょう。

## 24.6 テスト

**`Tests/StlAdapterTests.cpp`**（新規）

```cpp
#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StlAdapters.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <list>
#include <map>
#include <memory_resource>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

using namespace gmem::literals;

static_assert(gmem::ReportsUsableSize<gmem::SizeClassAllocator>);
static_assert(!gmem::ReportsUsableSize<gmem::LinearAllocator>);

namespace {

class StlAdapterTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_arena.Initialize({.reserveSize = 64_MiB}).has_value());
        m_linearRegion = *m_arena.CreateRegion({.name = "Linear", .size = 4_MiB});
        m_small = *m_arena.CreateRegion({.name = "Small", .size = 8_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        m_large = *m_arena.CreateRegion({.name = "Large", .size = 8_MiB});
        m_linear = gmem::LinearAllocator(*m_linearRegion);
        m_sizeClass.emplace(*m_small, *m_large);
    }

    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_linearRegion = nullptr;
    gmem::ArenaRegion* m_small = nullptr;
    gmem::ArenaRegion* m_large = nullptr;
    gmem::LinearAllocator m_linear;
    std::optional<gmem::SizeClassAllocator> m_sizeClass;
};

} // namespace

//------------------------------------------------------------------------------
// std::pmr
//------------------------------------------------------------------------------

TEST_F(StlAdapterTest, PmrVectorUsesLinearAllocator)
{
    gmem::MemoryResourceAdapter resource(m_linear);
    std::pmr::vector<int> values(&resource);
    for (int i = 0; i < 1000; ++i)
    {
        values.push_back(i);
    }
    EXPECT_TRUE(m_linear.Owns(values.data())); // 要素はリニアアロケータのメモリにある
    EXPECT_GT(m_linear.Used(), 1000 * sizeof(int)); // 再確保のたびに古い配列は捨てられたまま（解放されない）
}

TEST_F(StlAdapterTest, PmrNestedContainersPropagateResource)
{
    // pmr のコンテナは、要素のコンテナにも同じ resource を渡す（uses-allocator 構築）
    gmem::MemoryResourceAdapter resource(*m_sizeClass);
    std::pmr::unordered_map<int, std::pmr::string> names(&resource);
    names.emplace(1, "a fairly long string that does not fit in the small string buffer");
    EXPECT_EQ(names.at(1).get_allocator().resource(), &resource);
    EXPECT_TRUE(m_sizeClass->Owns(names.at(1).data()));
}

TEST_F(StlAdapterTest, PmrThrowsBadAllocWhenExhausted)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    gmem::MemoryResourceAdapter resource(tiny);
    std::pmr::vector<std::byte> bytes(&resource);
    EXPECT_THROW(bytes.resize(1024), std::bad_alloc);
}

TEST_F(StlAdapterTest, PmrFallsBackToUpstream)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    // 自分が尽きたら、upstream（ここではサイズクラス）に頼む
    gmem::MemoryResourceAdapter upstream(*m_sizeClass);
    gmem::MemoryResourceAdapter resource(tiny, &upstream);
    std::pmr::vector<std::byte> bytes(&resource);
    bytes.resize(1024);
    EXPECT_TRUE(m_sizeClass->Owns(bytes.data()));
}

//------------------------------------------------------------------------------
// StlAllocator
//------------------------------------------------------------------------------

TEST_F(StlAdapterTest, VectorWithStlAllocator)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    std::vector<int, Alloc> values{Alloc(*m_sizeClass)};
    for (int i = 0; i < 100; ++i)
    {
        values.push_back(i);
    }
    EXPECT_TRUE(m_sizeClass->Owns(values.data()));
    EXPECT_EQ(values[42], 42);
}

TEST_F(StlAdapterTest, NodeContainersAllocateNodesThroughRebind)
{
    // std::map は、int ではなく内部のノードの型でアロケータを作り直す（rebind）
    using Alloc = gmem::StlAllocator<std::pair<const int, int>, gmem::SizeClassAllocator>;
    std::map<int, int, std::less<>, Alloc> map{Alloc(*m_sizeClass)};
    for (int i = 0; i < 100; ++i)
    {
        map.emplace(i, i * i);
    }
    std::size_t usedBlocks = 0;
    for (std::uint32_t i = 0; i < gmem::SizeClassAllocator::kClassCount; ++i)
    {
        usedBlocks += m_sizeClass->GetClassStats(i).usedBlocks;
    }
    EXPECT_GE(usedBlocks, 100u); // 100 個のノード（と番兵のノード）がサイズクラスから確保されている
    EXPECT_EQ(map.at(9), 81);
}

TEST_F(StlAdapterTest, AllocateAtLeastReportsClassSize)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    Alloc alloc(*m_sizeClass);

    // int 5 個（20 バイト）は 32 バイトのクラスに入るので、実際には 8 個分使える
    const auto result = std::allocator_traits<Alloc>::allocate_at_least(alloc, 5);
    EXPECT_EQ(result.count, 8u);
    alloc.deallocate(result.ptr, result.count);
}

TEST_F(StlAdapterTest, VectorReserveUsesAllocateAtLeast)
{
    using Alloc = gmem::StlAllocator<int, gmem::SizeClassAllocator>;
    std::vector<int, Alloc> values{Alloc(*m_sizeClass)};
    values.reserve(5);
    // MSVC の std::vector は C++23 で allocate_at_least を使うので、余った分も容量になる
    EXPECT_EQ(values.capacity(), 8u);
}

TEST_F(StlAdapterTest, AllocatorsCompareByUnderlyingAllocator)
{
    gmem::SizeClassAllocator& sizeClass = *m_sizeClass;
    gmem::StlAllocator<int, gmem::SizeClassAllocator> a(sizeClass);
    gmem::StlAllocator<double, gmem::SizeClassAllocator> b(sizeClass);
    EXPECT_TRUE(a == b);

    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator other(buffer, sizeof(buffer));
    gmem::StlAllocator<int, gmem::LinearAllocator> c(other);
    gmem::StlAllocator<int, gmem::LinearAllocator> d(m_linear);
    EXPECT_FALSE(c == d);
}

TEST_F(StlAdapterTest, StlAllocatorThrowsWhenExhausted)
{
    alignas(16) std::byte buffer[256];
    gmem::LinearAllocator tiny(buffer, sizeof(buffer));
    std::vector<int, gmem::StlAllocator<int, gmem::LinearAllocator>> values{
        gmem::StlAllocator<int, gmem::LinearAllocator>(tiny)};
    EXPECT_THROW(values.resize(1000), std::bad_alloc);
}
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -56,12 +56,13 @@
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
+    <ClInclude Include="include\gmem\StlAdapters.h" />
     <ClInclude Include="include\gmem\ThreadCachedPool.h" />
     <ClInclude Include="include\gmem\ThreadSafeAllocator.h" />
     <ClInclude Include="include\gmem\TlsfAllocator.h" />
     <ClInclude Include="include\gmem\TypedPool.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -58,12 +58,13 @@
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="MultiThreadVerificationTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
+    <ClCompile Include="StlAdapterTests.cpp" />
     <ClCompile Include="ThreadCachedPoolTests.cpp" />
     <ClCompile Include="ThreadSafeAllocatorTests.cpp" />
     <ClCompile Include="TlsfAllocatorTests.cpp" />
     <ClCompile Include="VersionTests.cpp" />
     <ClCompile Include="VirtualMemoryTests.cpp" />
   </ItemGroup>
```


`PmrNestedContainersPropagateResource` は、pmr の便利な性質を確かめます。`std::pmr::unordered_map<int, std::pmr::string>` に要素を入れると、マップが自分の resource を、要素の文字列にも渡します（uses-allocator 構築）。文字列の中身まで、同じアロケータから確保されます。

## 24.7 ベンチマーク

**`Benchmarks/StlAdapterBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StlAdapters.h"

#include <benchmark/benchmark.h>

#include <map>
#include <memory_resource>
#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

constexpr int kElements = 10'000;

struct SizeClassStorage
{
    SizeClassStorage()
    {
        (void)arena.Initialize({.reserveSize = 256_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 64_MiB, .prefault = true});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 64_MiB, .prefault = true});
        allocator.emplace(*small, *large);
    }

    gmem::MemoryArena arena;
    std::optional<gmem::SizeClassAllocator> allocator;
};

//------------------------------------------------------------------------------
// std::map に 1 万個を挿入して、全部を捨てる（ノードの確保と解放が 1 万回ずつ起きる）
//------------------------------------------------------------------------------

void BM_MapInsert_StdAllocator(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::map<int, int> map;
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_StdAllocator)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_PmrUnsynchronizedPool(benchmark::State& state)
{
    std::pmr::unsynchronized_pool_resource pool; // 標準ライブラリのプール（上流は new_delete_resource）
    for (auto _ : state)
    {
        std::pmr::map<int, int> map(&pool);
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_PmrUnsynchronizedPool)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_PmrSizeClass(benchmark::State& state)
{
    SizeClassStorage storage;
    gmem::MemoryResourceAdapter resource(*storage.allocator);
    for (auto _ : state)
    {
        std::pmr::map<int, int> map(&resource);
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_PmrSizeClass)->Unit(benchmark::kMicrosecond);

void BM_MapInsert_StlAllocatorSizeClass(benchmark::State& state)
{
    SizeClassStorage storage;
    using Alloc = gmem::StlAllocator<std::pair<const int, int>, gmem::SizeClassAllocator>;
    for (auto _ : state)
    {
        std::map<int, int, std::less<>, Alloc> map{Alloc(*storage.allocator)};
        for (int i = 0; i < kElements; ++i)
        {
            map.emplace(i * 7919 % kElements, i);
        }
        benchmark::DoNotOptimize(map.size());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_MapInsert_StlAllocatorSizeClass)->Unit(benchmark::kMicrosecond);

//------------------------------------------------------------------------------
// フレームの一時的な配列：std::vector に 1 万個を push_back して捨てる
//------------------------------------------------------------------------------

void BM_VectorPushBack_StdAllocator(benchmark::State& state)
{
    for (auto _ : state)
    {
        std::vector<int> values;
        for (int i = 0; i < kElements; ++i)
        {
            values.push_back(i);
        }
        benchmark::DoNotOptimize(values.data());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_StdAllocator)->Unit(benchmark::kMicrosecond);

void BM_VectorPushBack_PmrMonotonic(benchmark::State& state)
{
    std::vector<std::byte> buffer(1_MiB);
    for (auto _ : state)
    {
        // 標準ライブラリのリニアアロケータ（monotonic_buffer_resource）
        std::pmr::monotonic_buffer_resource monotonic(buffer.data(), buffer.size(), std::pmr::null_memory_resource());
        std::pmr::vector<int> values(&monotonic);
        for (int i = 0; i < kElements; ++i)
        {
            values.push_back(i);
        }
        benchmark::DoNotOptimize(values.data());
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_PmrMonotonic)->Unit(benchmark::kMicrosecond);

void BM_VectorPushBack_StlAllocatorLinear(benchmark::State& state)
{
    std::vector<std::byte> buffer(1_MiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    using Alloc = gmem::StlAllocator<int, gmem::LinearAllocator>;
    for (auto _ : state)
    {
        {
            std::vector<int, Alloc> values{Alloc(linear)};
            for (int i = 0; i < kElements; ++i)
            {
                values.push_back(i);
            }
            benchmark::DoNotOptimize(values.data());
        }
        linear.Reset(); // フレームの終わり
    }
    state.SetItemsProcessed(state.iterations() * kElements);
}
BENCHMARK(BM_VectorPushBack_StlAllocatorLinear)->Unit(benchmark::kMicrosecond);

} // namespace
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -56,12 +56,13 @@
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="MultiThreadComparisonBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="StlAdapterBenchmarks.cpp" />
     <ClCompile Include="ThreadCachedPoolBenchmarks.cpp" />
     <ClCompile Include="ThreadSafeAllocatorBenchmarks.cpp" />
     <ClCompile Include="TlsfAllocatorBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="AllocationTrace.h" />
```


```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_MapInsert|BM_VectorPushBack" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

`std::map` に 1 万個を挿入して捨てる時間（中央値）です。

| アロケータ | 時間 |
|---|---|
| 標準（`new` / `delete`） | 814 µs |
| `std::pmr::unsynchronized_pool_resource` | 590 µs |
| サイズクラス（pmr 経由） | 506 µs |
| サイズクラス（`StlAllocator` 経由） | 485 µs |

`std::vector` に 1 万個を `push_back` して捨てる時間です。

| アロケータ | 時間 |
|---|---|
| 標準（`new` / `delete`） | 10.0 µs |
| `std::pmr::monotonic_buffer_resource` | 12.9 µs |
| リニア（`StlAllocator` 経由） | 8.4 µs |

**`map` では、アロケータで約 4 割速くなる。** ノードを 1 万回確保して解放するので、確保が速いほど効果があります。ただし、時間の大半は木の操作（ランダムな位置への挿入による、キャッシュミス）なので、アロケータを変えても数倍にはなりません。

**pmr の仮想関数のコストは小さい。** サイズクラスを pmr 経由で使っても、`StlAllocator` 経由（インライン展開される）との差は約 4% でした。1回の確保の処理（数ナノ秒〜十数ナノ秒）に比べて、仮想関数の呼び出しのコストは小さいのです。柔軟さを優先して pmr を選んでも、大きな損はありません。

**`vector` では、確保の回数が少ないので差は小さい。** 1 万個の `push_back` での確保は十数回だけです。標準ライブラリの `monotonic_buffer_resource` は、pmr の仮想関数と、`vector` が捨てた古い配列を再利用しないことによるキャッシュの効率の低下で、標準より遅くなりました。リニアアロケータの `StlAllocator` は、確保がインライン展開され、フレームの終わりの `Reset` 1回で後片付けが終わるので、最も速くなりました。

## まとめ

- 標準のアロケータ（型の一部）と `std::pmr`（ポインタで渡す）の、両方のアダプタを作った。前者は速く、後者は柔軟
- pmr の `do_allocate` は失敗したら例外を投げる必要がある。失敗したら upstream に頼み、既定では `std::bad_alloc` を投げる
- 標準のアロケータは、rebind のための変換コンストラクタ、等しさの比較、伝播の方針を正しく書く
- C++23 の `allocate_at_least` で、サイズクラスの切り上げで余った分もコンテナに使わせた。MSVC の `std::vector` は実際に使ってくれる
- pmr の仮想関数のコストは小さく、`map` への挿入ではアロケータの違いで約 4 割速くなった
