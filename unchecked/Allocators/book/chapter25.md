# 第25章 オブジェクト生成ヘルパとスコープ管理

[← 前章：標準ライブラリとの統合](chapter24.md) ｜ [目次へ戻る](README.md) ｜ [次章：デバッグ支援機能 →](chapter26.md)

本書のアロケータが返すのは「型のないメモリ」でした。オブジェクトを作るには、[第3章](chapter03.md)で説明したとおり、確保と構築、破棄と解放を、毎回2段階で書く必要があります。

```cpp
void* memory = heap.Allocate(sizeof(Enemy), alignof(Enemy));
Enemy* enemy = std::construct_at(static_cast<Enemy*>(memory), position);
// ...
std::destroy_at(enemy);
heap.Deallocate(enemy);
```

毎回こう書くのは面倒なうえ、間違いの元です。本章では、`new` / `delete` と同じくらい簡単にオブジェクトを作れるヘルパを作ります。さらに、リニアアロケータで作ったオブジェクトのデストラクタを、スコープを抜けるときにまとめて呼ぶ**スコープスタック**と、うっかりグローバルな `new` を使ってしまうことを検出する仕組みを作ります。

## 25.1 `New<T>` / `Delete<T>` / 配列版の実装

**`Allocators/include/gmem/New.h`**（新規）

```cpp
#pragma once

#include "gmem/Allocator.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// New / Delete：アロケータで確保して、コンストラクタ・デストラクタを呼ぶ
//------------------------------------------------------------------------------

// allocator で T を作る。確保に失敗したら nullptr（例外は投げない）
template <class T, Allocator A, class... Args>
[[nodiscard]] T* New(A& allocator, Args&&... args)
{
    void* memory = allocator.Allocate(sizeof(T), alignof(T));
    if (memory == nullptr)
    {
        return nullptr;
    }
    return std::construct_at(static_cast<T*>(memory), std::forward<Args>(args)...);
}

// New で作った object を壊して、allocator に返す。nullptr なら何もしない
template <class T, Allocator A>
void Delete(A& allocator, T* object) noexcept
{
    if (object == nullptr)
    {
        return;
    }
    // 基底クラスのポインタで渡された場合に備えて、オブジェクト全体の先頭を求める。
    // 多重継承では、基底クラスの部分はオブジェクトの途中にあることがある
    void* memory = object;
    if constexpr (std::is_polymorphic_v<T>)
    {
        memory = dynamic_cast<void*>(object);
    }
    std::destroy_at(object); // 仮想デストラクタなら、派生クラスのデストラクタが呼ばれる
    allocator.Deallocate(memory);
}

//------------------------------------------------------------------------------
// NewArray / DeleteArray：配列。要素の数を、配列の直前の見えない場所（ヘッダ）に記録しておく
//
//   [詰め物][要素の数][要素0][要素1]...
//                     ↑返すポインタ
//------------------------------------------------------------------------------

namespace detail {

template <class T>
inline constexpr std::size_t kArrayAlignment = std::max(alignof(T), alignof(std::size_t));

// 要素の数を書く場所から、配列の先頭までのバイト数（配列のアライメントに合わせる）
template <class T>
inline constexpr std::size_t kArrayHeaderSize = AlignUp(sizeof(std::size_t), kArrayAlignment<T>);

} // namespace detail

// allocator で、count 個の T を値初期化した配列を作る。失敗したら nullptr
template <class T, Allocator A>
[[nodiscard]] T* NewArray(A& allocator, std::size_t count)
{
    constexpr std::size_t header = detail::kArrayHeaderSize<T>;
    if (count > (SIZE_MAX - header) / sizeof(T))
    {
        return nullptr;
    }
    auto* memory = static_cast<std::byte*>(allocator.Allocate(header + count * sizeof(T), detail::kArrayAlignment<T>));
    if (memory == nullptr)
    {
        return nullptr;
    }
    ::new (memory + header - sizeof(std::size_t)) std::size_t(count);
    T* array = reinterpret_cast<T*>(memory + header);
    std::uninitialized_value_construct_n(array, count);
    return array;
}

// NewArray で作った配列の要素の数
template <class T>
[[nodiscard]] std::size_t ArrayCount(const T* array) noexcept
{
    return *std::launder(
        reinterpret_cast<const std::size_t*>(reinterpret_cast<const std::byte*>(array) - sizeof(std::size_t)));
}

// NewArray で作った配列の要素を、作ったのと逆の順番で壊して、allocator に返す
template <class T, Allocator A>
void DeleteArray(A& allocator, T* array) noexcept
{
    if (array == nullptr)
    {
        return;
    }
    const std::size_t count = ArrayCount(array);
    for (std::size_t i = count; i > 0; --i)
    {
        std::destroy_at(array + (i - 1));
    }
    allocator.Deallocate(reinterpret_cast<std::byte*>(array) - detail::kArrayHeaderSize<T>);
}

//------------------------------------------------------------------------------
// UniquePtr：アロケータに返す std::unique_ptr
//------------------------------------------------------------------------------

template <Allocator A>
class AllocatorDeleter
{
public:
    AllocatorDeleter() noexcept = default;
    explicit AllocatorDeleter(A& allocator) noexcept : m_allocator(&allocator) {}

    template <class T>
    void operator()(T* object) const noexcept
    {
        Delete(*m_allocator, object);
    }

private:
    A* m_allocator = nullptr;
};

template <class T, Allocator A>
using UniquePtr = std::unique_ptr<T, AllocatorDeleter<A>>;

// allocator で T を作り、UniquePtr に入れて返す。失敗したら空の UniquePtr
template <class T, Allocator A, class... Args>
[[nodiscard]] UniquePtr<T, A> MakeUnique(A& allocator, Args&&... args)
{
    return UniquePtr<T, A>(New<T>(allocator, std::forward<Args>(args)...), AllocatorDeleter<A>(allocator));
}

} // namespace gmem
```


### `New` と `Delete`

`New<T>(allocator, args...)` は、`sizeof(T)` と `alignof(T)` で確保し、`std::construct_at` で引数を完全転送してオブジェクトを作ります。確保に失敗したら `nullptr` を返します。本書のアロケータの方針に合わせて、例外は投げません。

`Delete(allocator, object)` は、`std::destroy_at` でデストラクタを呼んでから、メモリを返します。

### 多重継承の落とし穴

`Delete` には、1つ気をつける点があります。基底クラスのポインタで渡されたオブジェクトを解放する場合です。

```cpp
struct Derived : Base, Mixin { ... };
Mixin* mixin = New<Derived>(heap); // Mixin の部分は、オブジェクトの先頭から少しずれた位置にある
Delete(heap, mixin);               // ずれたアドレスを Deallocate に渡すと、壊れる
```

多重継承では、2番目以降の基底クラスの部分は、オブジェクトの先頭ではない位置にあります。そのアドレスをそのままアロケータに返すと、確保したブロックの先頭ではないので、アロケータの管理情報を壊してしまいます（`delete` は、コンパイラがこの調整を自動で行います）。

そこで、型が多態的（仮想関数を持つ）なら、`dynamic_cast<void*>(object)` で**オブジェクト全体の先頭**のアドレスを求めてから解放します。`dynamic_cast<void*>` は、多態的な型のポインタを、最も派生したオブジェクトの先頭へのポインタに変換する、あまり知られていない使い方です。テストの `DeleteThroughSecondaryBaseFreesWholeObject` で確かめています。

### 配列

`NewArray<T>(allocator, count)` は、配列の直前に**要素の数**を記録しておきます。`DeleteArray` は、その数を読んで、全要素のデストラクタを（作ったのと逆の順番で）呼んでから解放します。`new[]` / `delete[]` も、内部で同じことをしています。

```text
[詰め物][要素の数][要素0][要素1]...
                  ↑ 返すポインタ（T のアライメントにそろう）
```

要素の数を書く場所は、配列のアライメントを崩さないように、ヘッダ全体の大きさを `max(alignof(T), alignof(size_t))` の倍数にしています。64 バイト境界の型の配列でも、要素は 64 バイト境界にそろいます（テストの `OverAlignedArray`）。

## 25.2 アロケータ対応 `UniquePtr`

`std::unique_ptr` は、2番目のテンプレート引数で**削除子**（deleter）を指定できます。アロケータに返す削除子 `AllocatorDeleter<A>` を作れば、`New` で作ったオブジェクトを `std::unique_ptr` で管理できます。

```cpp
gmem::UniquePtr<Enemy, gmem::TlsfAllocator> enemy = gmem::MakeUnique<Enemy>(heap, position);
// スコープを抜けると、Delete(heap, enemy) が呼ばれる
```

削除子はアロケータへのポインタを1つ持つので、`UniquePtr` は通常の `std::unique_ptr`（ポインタ1つ）より大きく、ポインタ2つ分になります。メモリを節約したい場面では、アロケータが1つに決まっているなら、アロケータをグローバルに参照する空の削除子を作る方法もあります。

## 25.3 スコープスタック：デストラクタ呼び出し付きのフレーム一時確保

### リニアアロケータの弱点

[第7章](chapter07.md)のリニアアロケータには、「デストラクタが呼ばれない」という弱点がありました。`Reset` や `RewindTo` はメモリを巻き戻すだけなので、`std::string` や `std::vector` のように自分でメモリを確保している型を置くと、そのメモリがリークします。

### ファイナライザの連鎖

この弱点を解決するのが、**スコープスタック**です。2010 年に Andreas Fredriksson（DICE）が「Scope Stack Allocation」として発表した手法で、Frostbite エンジンで使われていました。

考え方は単純です。デストラクタが必要なオブジェクトを作るときだけ、オブジェクトの直前に**後片付けの記録**（ファイナライザ）を置きます。記録には、そのオブジェクトの型に合わせたデストラクタを呼ぶ関数へのポインタと、1つ前の記録へのポインタを書きます。

```text
[記録3: 壊す関数, 次→記録2][オブジェクト3] ...
[記録2: 壊す関数, 次→記録1][オブジェクト2] ...
[記録1: 壊す関数, 次→なし ][オブジェクト1] ...
 ↑ スコープは最後の記録（記録3）を覚えている
```

スコープが壊れるとき、最後の記録から順にたどってデストラクタを呼び、最後にリニアアロケータを巻き戻します。作ったのと逆の順番で壊されるので、C++ のローカル変数と同じ規則になります。

**`Allocators/include/gmem/ScopeStack.h`**（新規）

```cpp
#pragma once

#include "gmem/LinearAllocator.h"

#include <cstddef>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ScopeStack
//   リニアアロケータの上で、スコープを抜けるときにデストラクタを呼ぶ仕組み。
//   デストラクタが必要なオブジェクトを作るときは、オブジェクトの直前に「後片付けの記録」（ファイナライザ）を置き、
//   記録をつないだリストを作る。スコープが壊れるとき、記録を新しい順にたどってデストラクタを呼び、
//   最後にリニアアロケータを巻き戻す。
//   トリビアルに破棄できる型には記録を作らないので、リニアアロケータと同じコストで確保できる。
//   （Andreas Fredriksson「Scope Stack Allocation」の考え方）
//------------------------------------------------------------------------------

class ScopeStack
{
public:
    // allocator の現在の位置から始まるスコープを作る
    explicit ScopeStack(LinearAllocator& allocator) noexcept
        : m_allocator(allocator), m_marker(allocator.GetMarker())
    {
    }

    // スコープを抜ける：作ったオブジェクトを新しい順に壊し、メモリを巻き戻す
    ~ScopeStack()
    {
        for (Finalizer* finalizer = m_finalizers; finalizer != nullptr;)
        {
            Finalizer* next = finalizer->next;
            finalizer->destroy(ObjectOf(finalizer));
            finalizer = next;
        }
        m_allocator.RewindTo(m_marker);
    }

    ScopeStack(const ScopeStack&) = delete;
    ScopeStack& operator=(const ScopeStack&) = delete;

    // T を作る。デストラクタはスコープを抜けるときに呼ばれる。失敗したら nullptr
    template <class T, class... Args>
    [[nodiscard]] T* New(Args&&... args)
    {
        if constexpr (std::is_trivially_destructible_v<T>)
        {
            // 後片付けが要らないので、記録を作らない
            void* memory = m_allocator.Allocate(sizeof(T), alignof(T));
            return memory != nullptr ? std::construct_at(static_cast<T*>(memory), std::forward<Args>(args)...)
                                     : nullptr;
        }
        else
        {
            // [記録][詰め物][T] の順に置く。記録からオブジェクトの位置は一定のバイト数で求まる
            constexpr std::size_t offset = ObjectOffset<T>();
            void* memory = m_allocator.Allocate(offset + sizeof(T), std::max(alignof(Finalizer), alignof(T)));
            if (memory == nullptr)
            {
                return nullptr;
            }
            T* object = std::construct_at(reinterpret_cast<T*>(static_cast<std::byte*>(memory) + offset),
                                          std::forward<Args>(args)...);
            // コンストラクタが成功してから記録をつなぐ（例外で途中で抜けたら、壊す必要がない）
            m_finalizers = ::new (memory) Finalizer{&DestroyObject<T>, m_finalizers, offset};
            return object;
        }
    }

    // デストラクタの要らない生のメモリ
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_allocator.Allocate(size, alignment);
    }

private:
    struct Finalizer
    {
        void (*destroy)(void* object); // オブジェクトの型に合わせたデストラクタの呼び出し
        Finalizer* next;               // 1つ前に作ったオブジェクトの記録
        std::size_t objectOffset;      // 記録からオブジェクトまでのバイト数
    };

    template <class T>
    static constexpr std::size_t ObjectOffset() noexcept
    {
        return AlignUp(sizeof(Finalizer), alignof(T));
    }

    template <class T>
    static void DestroyObject(void* object) noexcept
    {
        std::destroy_at(static_cast<T*>(object));
    }

    static void* ObjectOf(Finalizer* finalizer) noexcept
    {
        return reinterpret_cast<std::byte*>(finalizer) + finalizer->objectOffset;
    }

    LinearAllocator& m_allocator;
    LinearAllocator::Marker m_marker;
    Finalizer* m_finalizers = nullptr;
};

} // namespace gmem
```


### トリビアルな型には記録を作らない

`std::is_trivially_destructible_v<T>` が真の型（`int`、POD の構造体など）は、デストラクタを呼ぶ必要がないので、記録を作りません。この判定は `if constexpr` でコンパイル時に行われるので、トリビアルな型の確保は、リニアアロケータとまったく同じコストです（テストの `TrivialTypesNeedNoFinalizer`）。

### 型を消したデストラクタ

記録には、オブジェクトの型は書けません（いろいろな型のオブジェクトの記録を、1つのリストにつなぐため）。そこで、`DestroyObject<T>` という関数テンプレートを型ごとに実体化し、その関数ポインタを記録に入れています。`void*` を受け取って `T*` に戻してからデストラクタを呼ぶ関数です。このように、テンプレートで型ごとの関数を作り、関数ポインタで型の違いを隠す手法を、**型消去**（type erasure）と呼びます。

### 入れ子のスコープ

スコープスタックは入れ子にできます。内側のスコープは、外側のスコープが使っているリニアアロケータの続きから始まり、内側のスコープが壊れると、内側の分だけが壊され、巻き戻されます。

```cpp
void UpdateLevel(gmem::LinearAllocator& frame)
{
    gmem::ScopeStack levelScope(frame);
    auto* navQuery = levelScope.New<NavMeshQuery>(...);   // デストラクタを持つ
    for (auto& area : areas)
    {
        gmem::ScopeStack areaScope(frame);                 // エリアごとの一時データ
        auto* path = areaScope.New<std::vector<Vec3>>();   // ループの1回ごとに壊される
        // ...
    }
} // navQuery のデストラクタが呼ばれ、frame は巻き戻される
```

## 25.4 グローバル `operator new` を禁止・検出する仕組み

### なぜ検出したいのか

アロケータを整備しても、エンジンのどこかで `new` や `std::vector`（既定のアロケータ）を使っていれば、そこでは汎用のヒープが使われます。特に、**ゲームループの中**での `new` は、[第1章](chapter01.md)で述べた問題（時間が予測できない、断片化）の原因になります。

コードレビューだけで全部を見つけるのは困難です。そこで、グローバルな `operator new` を置き換えて、呼ばれた回数を数え、「ここでは new を使ってはいけない」という範囲で呼ばれたら、アサートで知らせる仕組みを作ります。

**`Allocators/include/gmem/GlobalNewHook.h`**（新規）

```cpp
#pragma once

#include "gmem/Config.h"

#include <cstddef>
#include <cstdint>
#include <new>

//------------------------------------------------------------------------------
// グローバルな operator new / delete の使用を数え、禁止した範囲で使われたら知らせる仕組み。
//
// 使い方：実行ファイルの .cpp のどれか1つに、次のマクロを1回だけ書く（グローバルな new / delete が置き換わる）
//   GMEM_DEFINE_GLOBAL_NEW_HOOKS()
// そのうえで、new を使ってはいけない範囲を ScopedForbidGlobalNew で囲む。
//------------------------------------------------------------------------------

namespace gmem {

// これまでにグローバルな operator new が呼ばれた回数（全スレッドの合計）
[[nodiscard]] std::uint64_t GlobalNewCount() noexcept;

// 生きている間、このスレッドでのグローバルな operator new をアサートの失敗として知らせる
class ScopedForbidGlobalNew
{
public:
    ScopedForbidGlobalNew() noexcept;
    ~ScopedForbidGlobalNew();
    ScopedForbidGlobalNew(const ScopedForbidGlobalNew&) = delete;
    ScopedForbidGlobalNew& operator=(const ScopedForbidGlobalNew&) = delete;
};

namespace detail {

// 置き換えた operator new / delete から呼ぶ
[[nodiscard]] void* GlobalNewHook(std::size_t size, std::size_t alignment) noexcept;
void GlobalDeleteHook(void* ptr, bool aligned) noexcept;

} // namespace detail
} // namespace gmem

// 置き換えるのは、単体の確保・解放の 4 つだけでよい。配列版、nothrow 版、大きさ付きの delete の
// 既定の実装は、これらを呼ぶように決められている
#define GMEM_DEFINE_GLOBAL_NEW_HOOKS()                                                         \
    void* operator new(std::size_t size)                                                      \
    {                                                                                         \
        if (void* ptr = ::gmem::detail::GlobalNewHook(size, 0))                               \
        {                                                                                     \
            return ptr;                                                                       \
        }                                                                                     \
        throw std::bad_alloc();                                                               \
    }                                                                                         \
    void* operator new(std::size_t size, std::align_val_t alignment)                          \
    {                                                                                         \
        if (void* ptr = ::gmem::detail::GlobalNewHook(size, static_cast<std::size_t>(alignment))) \
        {                                                                                     \
            return ptr;                                                                       \
        }                                                                                     \
        throw std::bad_alloc();                                                               \
    }                                                                                         \
    void operator delete(void* ptr) noexcept                                                  \
    {                                                                                         \
        ::gmem::detail::GlobalDeleteHook(ptr, false);                                         \
    }                                                                                         \
    void operator delete(void* ptr, std::align_val_t) noexcept                                \
    {                                                                                         \
        ::gmem::detail::GlobalDeleteHook(ptr, true);                                          \
    }
```


**`Allocators/src/GlobalNewHook.cpp`**（新規）

```cpp
#include "gmem/GlobalNewHook.h"

#include "gmem/Assert.h"

#include <malloc.h>

#include <atomic>
#include <cstdlib>

namespace gmem {
namespace {

std::atomic<std::uint64_t> g_newCount{0};
thread_local int t_forbidDepth = 0; // 0 より大きければ、このスレッドでは new が禁止されている
thread_local bool t_insideHook = false; // アサートのハンドラの中で new が呼ばれても、繰り返し知らせない

} // namespace

std::uint64_t GlobalNewCount() noexcept
{
    return g_newCount.load(std::memory_order_relaxed);
}

ScopedForbidGlobalNew::ScopedForbidGlobalNew() noexcept
{
    ++t_forbidDepth;
}

ScopedForbidGlobalNew::~ScopedForbidGlobalNew()
{
    --t_forbidDepth;
}

namespace detail {

void* GlobalNewHook(std::size_t size, std::size_t alignment) noexcept
{
    g_newCount.fetch_add(1, std::memory_order_relaxed);
    if (t_forbidDepth > 0 && !t_insideHook)
    {
        t_insideHook = true;
        GMEM_ASSERT(false, "禁止された範囲で、グローバルな operator new が使われました");
        t_insideHook = false;
    }
    if (size == 0)
    {
        size = 1; // 大きさ 0 の new も、異なるポインタを返す決まり
    }
    // アライメント付きの new は _aligned_malloc、普通の new は malloc で確保する
    return alignment == 0 ? std::malloc(size) : ::_aligned_malloc(size, alignment);
}

void GlobalDeleteHook(void* ptr, bool aligned) noexcept
{
    if (aligned)
    {
        ::_aligned_free(ptr);
    }
    else
    {
        std::free(ptr);
    }
}

} // namespace detail
} // namespace gmem
```


### `operator new` の置き換え

C++ では、グローバルな `operator new` と `operator delete` を、プログラムの中で1回だけ定義し直すことができます（置き換え可能な関数）。置き換えは**実行ファイルの中**で行う必要があるので、ライブラリには定義を書かず、`GMEM_DEFINE_GLOBAL_NEW_HOOKS()` というマクロを用意して、実行ファイルの .cpp のどれか1つに書いてもらう形にしました。

置き換えるのは、普通の `new`、アライメント付きの `new`（C++17、`std::align_val_t`）、それぞれの `delete` の 4 つだけです。配列版（`new[]`）、例外を投げない版（`nothrow`）、大きさ付きの `delete` の既定の実装は、これらを呼ぶように規格で決められているので、置き換える必要はありません。

### 禁止する範囲

`ScopedForbidGlobalNew` は、生きている間、そのスレッドでのグローバルな `new` を禁止します。禁止の深さは `thread_local` の変数で数えるので、他のスレッドには影響しません。

```cpp
void GameLoopFrame()
{
    gmem::ScopedForbidGlobalNew forbid; // フレームの処理の中では new を使ってはいけない
    Update();
    Render();
}
```

禁止の範囲で `new` が呼ばれると、アサートに失敗します。デバッガで止まれば、コールスタックから、どこで `new` が使われたかが分かります。アサートのハンドラの中で再び `new` が呼ばれても、繰り返し知らせないように、`t_insideHook` で再入を防いでいます。

テストの実行ファイルでは、`NewAndScopeTests.cpp` にこのマクロを書いています。テストの `OwnAllocatorsAreAllowedInForbiddenScope` では、禁止の範囲の中でも、本書のアロケータ（スコープスタック、`NewArray`）は問題なく使えることを確かめています。

## 25.5 テスト

**`Tests/NewAndScopeTests.cpp`**（新規）

```cpp
#include "TestUtil.h"

#include "gmem/GlobalNewHook.h"
#include "gmem/LinearAllocator.h"
#include "gmem/New.h"
#include "gmem/ScopeStack.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

// テストの実行ファイル全体で、グローバルな new / delete を置き換える（この行はプログラムに1つだけ）
GMEM_DEFINE_GLOBAL_NEW_HOOKS()

using namespace gmem::literals;

namespace {

// 生きているオブジェクトの数を数える
struct Tracked
{
    static inline int s_alive = 0;
    static inline std::vector<int>* s_destroyOrder = nullptr;

    int id;
    std::string name; // デストラクタが必要な型にするため

    explicit Tracked(int i) : id(i), name("tracked object with a long name " + std::to_string(i)) { ++s_alive; }
    ~Tracked()
    {
        --s_alive;
        if (s_destroyOrder != nullptr)
        {
            s_destroyOrder->push_back(id);
        }
    }
};

struct Base
{
    virtual ~Base() = default;
    int baseValue = 1;
};

struct Mixin
{
    virtual ~Mixin() = default;
    double mixinValue = 2.0;
};

// 多重継承：Mixin の部分は、オブジェクトの先頭ではない位置にある
struct Derived : Base, Mixin
{
    static inline int s_destroyed = 0;
    ~Derived() override { ++s_destroyed; }
    char payload[64]{};
};

class NewTest : public ::testing::Test
{
protected:
    NewTest() : m_buffer(1_MiB), m_heap(m_buffer.data(), m_buffer.size()) {}

    std::vector<std::byte> m_buffer;
    gmem::TlsfAllocator m_heap;
};

} // namespace

//------------------------------------------------------------------------------
// New / Delete
//------------------------------------------------------------------------------

TEST_F(NewTest, NewAndDelete)
{
    Tracked* t = gmem::New<Tracked>(m_heap, 7);
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->id, 7);
    EXPECT_EQ(Tracked::s_alive, 1);
    gmem::Delete(m_heap, t);
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, DeleteThroughSecondaryBaseFreesWholeObject)
{
    Derived* derived = gmem::New<Derived>(m_heap);
    Mixin* mixin = derived; // 多重継承の2番目の基底クラス：アドレスがずれる
    ASSERT_NE(static_cast<void*>(mixin), static_cast<void*>(derived));

    gmem::Delete(m_heap, mixin); // オブジェクト全体の先頭を求めて解放する
    EXPECT_EQ(Derived::s_destroyed, 1);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(NewTest, ArraysRememberTheirCount)
{
    Tracked::s_alive = 0;
    // Tracked は既定のコンストラクタを持たないので、ここでは int と string の配列で確かめる
    int* numbers = gmem::NewArray<int>(m_heap, 100);
    ASSERT_NE(numbers, nullptr);
    EXPECT_EQ(gmem::ArrayCount(numbers), 100u);
    EXPECT_EQ(numbers[99], 0); // 値初期化される
    gmem::DeleteArray(m_heap, numbers);

    std::string* strings = gmem::NewArray<std::string>(m_heap, 10);
    for (int i = 0; i < 10; ++i)
    {
        strings[i] = "string number " + std::to_string(i) + " which is long enough to allocate";
    }
    gmem::DeleteArray(m_heap, strings); // 要素ごとにデストラクタが呼ばれる
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, OverAlignedArray)
{
    struct alignas(64) Vec4
    {
        float v[16];
    };
    Vec4* vectors = gmem::NewArray<Vec4>(m_heap, 8);
    ASSERT_NE(vectors, nullptr);
    EXPECT_TRUE(gmem::IsAligned(vectors, 64));
    EXPECT_EQ(gmem::ArrayCount(vectors), 8u);
    gmem::DeleteArray(m_heap, vectors);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, UniquePtrReturnsToAllocator)
{
    {
        auto t = gmem::MakeUnique<Tracked>(m_heap, 3);
        ASSERT_NE(t, nullptr);
        EXPECT_EQ(Tracked::s_alive, 1);
        EXPECT_EQ(m_heap.GetStats().usedBlocks, 1u);
    }
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

//------------------------------------------------------------------------------
// ScopeStack
//------------------------------------------------------------------------------

TEST(ScopeStackTest, DestroysObjectsInReverseOrderAndRewinds)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    std::vector<int> order;
    Tracked::s_destroyOrder = &order;
    {
        gmem::ScopeStack scope(linear);
        (void)scope.New<Tracked>(1);
        (void)scope.New<Tracked>(2);
        (void)scope.New<Tracked>(3);
        EXPECT_EQ(Tracked::s_alive, 3);
        EXPECT_GT(linear.Used(), 0u);
    }
    Tracked::s_destroyOrder = nullptr;
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(order, (std::vector<int>{3, 2, 1})); // 作ったのと逆の順番で壊される
    EXPECT_EQ(linear.Used(), 0u);
}

TEST(ScopeStackTest, TrivialTypesNeedNoFinalizer)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    gmem::ScopeStack scope(linear);
    (void)scope.New<int>(5);
    EXPECT_EQ(linear.Used(), sizeof(int)); // 後片付けの記録がない
}

TEST(ScopeStackTest, NestedScopes)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    {
        gmem::ScopeStack outer(linear);
        (void)outer.New<Tracked>(1);
        {
            gmem::ScopeStack inner(linear); // 外側のスコープの続きから始まる
            (void)inner.New<Tracked>(2);
            EXPECT_EQ(Tracked::s_alive, 2);
        }
        EXPECT_EQ(Tracked::s_alive, 1); // 内側のスコープの分だけ壊された
    }
    EXPECT_EQ(Tracked::s_alive, 0);
}

//------------------------------------------------------------------------------
// グローバルな new の検出
//------------------------------------------------------------------------------

TEST(GlobalNewHookTest, CountsGlobalNew)
{
    const auto before = gmem::GlobalNewCount();
    auto* p = new int(42);
    delete p;
    EXPECT_GT(gmem::GlobalNewCount(), before);
}

TEST(GlobalNewHookTest, ForbiddenScopeReportsGlobalNew)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;
    {
        gmem::ScopedForbidGlobalNew forbid;
        std::vector<int> values; // std::vector は既定で new を使う
        values.push_back(1);
    }
    EXPECT_GE(catcher.Count(), 1);
}

TEST(GlobalNewHookTest, OwnAllocatorsAreAllowedInForbiddenScope)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    std::vector<std::byte> buffer(64_KiB); // 禁止の範囲の外で用意する
    gmem::LinearAllocator linear(buffer.data(), buffer.size());

    gmem::test::ScopedAssertCatcher catcher;
    {
        gmem::ScopedForbidGlobalNew forbid;
        gmem::ScopeStack scope(linear);
        (void)scope.New<int>(1); // 本書のアロケータは new を使わない
        (void)gmem::NewArray<float>(linear, 100);
    }
    EXPECT_EQ(catcher.Count(), 0);
}
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -41,23 +41,26 @@
     <ClInclude Include="include\gmem\BuddyAllocator.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
+    <ClInclude Include="include\gmem\GlobalNewHook.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\JobSystem.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\Lock.h" />
     <ClInclude Include="include\gmem\LockFreePool.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
+    <ClInclude Include="include\gmem\New.h" />
     <ClInclude Include="include\gmem\PerWorkerAllocators.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
+    <ClInclude Include="include\gmem\ScopeStack.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\SpinLock.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\StlAdapters.h" />
     <ClInclude Include="include\gmem\ThreadCachedPool.h" />
@@ -74,12 +77,13 @@
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\AtomicLinearAllocator.cpp" />
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
+    <ClCompile Include="src\GlobalNewHook.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
     <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PerWorkerAllocators.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -54,12 +54,13 @@
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="LockFreePoolTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="MultiThreadVerificationTests.cpp" />
+    <ClCompile Include="NewAndScopeTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
     <ClCompile Include="StlAdapterTests.cpp" />
     <ClCompile Include="ThreadCachedPoolTests.cpp" />
```


## 25.6 ベンチマーク

**`Benchmarks/NewAndScopeBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/New.h"
#include "gmem/ScopeStack.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <memory>
#include <vector>

using namespace gmem::literals;

namespace {

// デストラクタで後片付けをするオブジェクト（デストラクタが空でない型）
struct Particle
{
    float position[3]{};
    float velocity[3]{};
    int* counter;

    explicit Particle(int* c) : counter(c) {}
    ~Particle() { ++*counter; }
};

constexpr int kObjects = 1000;

// 1000 個のオブジェクトを作って、全部を壊す：グローバルな new / delete
void BM_Objects_GlobalNewDelete(benchmark::State& state)
{
    int destroyed = 0;
    std::vector<Particle*> objects(kObjects);
    for (auto _ : state)
    {
        for (auto& p : objects)
        {
            p = new Particle(&destroyed);
        }
        for (auto* p : objects)
        {
            delete p;
        }
    }
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_GlobalNewDelete);

// gmem::New / Delete + TLSF
void BM_Objects_NewDeleteTlsf(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    gmem::TlsfAllocator heap(buffer.data(), buffer.size());
    int destroyed = 0;
    std::vector<Particle*> objects(kObjects);
    for (auto _ : state)
    {
        for (auto& p : objects)
        {
            p = gmem::New<Particle>(heap, &destroyed);
        }
        for (auto* p : objects)
        {
            gmem::Delete(heap, p);
        }
    }
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_NewDeleteTlsf);

// ScopeStack：作るのはリニアアロケータ、壊すのはスコープの終わりにまとめて
void BM_Objects_ScopeStack(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    int destroyed = 0;
    for (auto _ : state)
    {
        gmem::ScopeStack scope(linear);
        for (int i = 0; i < kObjects; ++i)
        {
            benchmark::DoNotOptimize(scope.New<Particle>(&destroyed));
        }
    } // ここで 1000 個のデストラクタが呼ばれ、メモリが巻き戻される
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_ScopeStack);

} // namespace
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -52,12 +52,13 @@
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="LockFreePoolBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="MultiThreadComparisonBenchmarks.cpp" />
+    <ClCompile Include="NewAndScopeBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
     <ClCompile Include="StlAdapterBenchmarks.cpp" />
     <ClCompile Include="ThreadCachedPoolBenchmarks.cpp" />
```


デストラクタを持つオブジェクトを 1000 個作って、全部を壊す時間（中央値）です。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_Objects_" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

| 方法 | 時間 | 1個あたり |
|---|---|---|
| グローバルな `new` / `delete` | 26.1 µs | 26 ns |
| `gmem::New` / `Delete` + TLSF | 13.2 µs | 13 ns |
| `ScopeStack` | 3.4 µs | 3.4 ns |

スコープスタックは、`new` / `delete` の約 8 倍速く、デストラクタも確実に呼ばれます。確保はリニアアロケータの切り出しと記録の書き込みだけ、後片付けは記録をたどってデストラクタを呼ぶだけで、空きブロックの管理が一切ないからです。

## まとめ

- `New` / `Delete` で、確保と構築、破棄と解放を1回の呼び出しにまとめた。多態的な型は `dynamic_cast<void*>` でオブジェクト全体の先頭を求めてから解放する
- `NewArray` / `DeleteArray` は、配列の直前に要素の数を記録する。アライメントを崩さないようにヘッダの大きさを決める
- アロケータに返す削除子で、`std::unique_ptr` をアロケータと組み合わせた
- スコープスタックは、デストラクタが必要なオブジェクトの直前に後片付けの記録を置き、スコープを抜けるときに逆の順番で壊す。トリビアルな型にはコストがかからない
- グローバルな `operator new` を置き換えて、禁止した範囲での使用をアサートで検出できるようにした
