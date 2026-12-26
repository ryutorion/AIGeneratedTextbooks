# 第4章 アロケータ共通インターフェースの設計

[← 前章：メモリの基礎知識](chapter03.md) ｜ [目次へ戻る](README.md) ｜ [次章：システムメモリの一括確保とメモリアリーナ →](chapter05.md)

本書では十種類以上のアロケータを作ります。それぞれの中身はまったく違いますが、外から見た使い方はそろえておく必要があります。使い方がそろっていれば、アロケータを差し替えて速さを比べたり、同じテストを全部のアロケータに対して実行したりできるからです。

本章では、すべてのアロケータが守る**共通の契約**を決め、それを C++ の concept と抽象クラスで表現します。あわせて、すべてのアロケータが使う部品（設定、アサート、アライメントの計算、エラーの型）を作ります。

## 4.1 設計目標

共通インターフェースの設計目標は次の3つです。

1. **ゼロオーバーヘッド。** 具体的なアロケータを直接使う場合は、関数呼び出しがインライン展開され、余分なコストが一切かからないこと。アロケータは1フレームに何万回も呼ばれるので、仮想関数の呼び出し1回分のコストも積み重なります。
2. **テストしやすいこと。** すべてのアロケータに同じテストを当てられること。[第6章](chapter06.md)で作る共通テストは、この章のインターフェースを前提にします。
3. **差し替えられること。** 実行時に「このサブシステムにはこのアロケータを使う」と選べること。たとえば、ツールのビルドではデバッグ機能付きのアロケータを渡すといった使い方です。

1と3は矛盾します。ゼロオーバーヘッドを求めるなら、どのアロケータを使うかをコンパイル時に決める必要があります。実行時に差し替えるなら、仮想関数などの間接呼び出しが必要です。本書では、両方を用意して使い分けます。

## 4.2 静的多態（concept）と動的多態（仮想関数）

| | 静的多態（テンプレート + concept） | 動的多態（仮想関数） |
|---|---|---|
| アロケータを決める時点 | コンパイル時 | 実行時 |
| 呼び出しのコスト | なし（インライン展開できる） | 仮想関数呼び出し（数 ns、インライン展開できない） |
| 使う側のコード | テンプレートになる | 普通のクラスや関数のまま |
| コンパイル時間・コードサイズ | 増える | 増えない |
| 向いている場面 | 内側のループ、コンテナの内部 | サブシステムの境界、設定で選ぶ場面 |

ゲームエンジンでよく使われるのは、次のような組み合わせです。

- パーティクルシステムの内部のように、頻繁に確保する場所では具体的なアロケータの型を直接使う（静的多態）
- 「レンダラーにはこのアロケータを渡す」のような、サブシステムの境界では抽象インターフェースを使う（動的多態）

本書では、静的多態のための `Allocator` concept と、動的多態のための `IAllocator` 抽象クラス、そして両者をつなぐ `AllocatorAdapter` を作ります。

```mermaid
flowchart LR
    Concrete["具体的なアロケータ<br/>（LinearAllocator など）"] -->|満たす| Concept["Allocator concept"]
    Concrete -->|包む| Adapter["AllocatorAdapter&lt;A&gt;"]
    Adapter -->|継承| Interface["IAllocator"]
    Template["テンプレートの利用者"] -->|直接呼ぶ| Concrete
    Runtime["実行時に選ぶ利用者"] -->|仮想関数で呼ぶ| Interface
```

## 4.3 土台：設定ヘッダとアサート

インターフェースの前に、すべてのヘッダが使う部品を作ります。

### 設定ヘッダ `Config.h`

ライブラリ全体の設定を1つのヘッダにまとめます。すべてのヘッダは、最初にこのファイルを（直接または間接に）読み込みます。

**`Allocators/include/gmem/Config.h`**（新規）

```cpp
#pragma once

// gmem ライブラリ全体の設定。すべてのヘッダはまずこのファイルを読み込む。

//------------------------------------------------------------------------------
// 対応プラットフォーム
//------------------------------------------------------------------------------

#if !defined(_WIN64)
#error "gmem は x64 の Windows だけを対象にしています"
#endif

#if !defined(_MSVC_LANG) || _MSVC_LANG < 202302L
#error "gmem には C++23（/std:c++23preview 以降）が必要です"
#endif

//------------------------------------------------------------------------------
// ビルド構成（Build/Common.props で定義する。定義されていなければ _DEBUG から決める）
//------------------------------------------------------------------------------

#if !defined(GMEM_CONFIG_DEBUG) && !defined(GMEM_CONFIG_PROFILE) && !defined(GMEM_CONFIG_RELEASE)
#if defined(_DEBUG)
#define GMEM_CONFIG_DEBUG 1
#else
#define GMEM_CONFIG_RELEASE 1
#endif
#endif

#if !defined(GMEM_CONFIG_DEBUG)
#define GMEM_CONFIG_DEBUG 0
#endif
#if !defined(GMEM_CONFIG_PROFILE)
#define GMEM_CONFIG_PROFILE 0
#endif
#if !defined(GMEM_CONFIG_RELEASE)
#define GMEM_CONFIG_RELEASE 0
#endif

#if (GMEM_CONFIG_DEBUG + GMEM_CONFIG_PROFILE + GMEM_CONFIG_RELEASE) != 1
#error "GMEM_CONFIG_DEBUG / GMEM_CONFIG_PROFILE / GMEM_CONFIG_RELEASE のどれか1つだけを 1 にしてください"
#endif

//------------------------------------------------------------------------------
// 機能のスイッチ（コンパイラオプションで上書きできる）
//------------------------------------------------------------------------------

// アサート：Debug と Profile で有効
#if !defined(GMEM_ENABLE_ASSERTS)
#define GMEM_ENABLE_ASSERTS (GMEM_CONFIG_DEBUG || GMEM_CONFIG_PROFILE)
#endif

//------------------------------------------------------------------------------
// コンパイラ固有の機能
//------------------------------------------------------------------------------

#define GMEM_FORCEINLINE __forceinline
#define GMEM_NOINLINE __declspec(noinline)
#define GMEM_DEBUG_BREAK() __debugbreak()
```


ポイントは次のとおりです。

- **対応環境の確認。** x64 の Windows と C++23 以外ではコンパイルエラーにします。対応していない環境で中途半端に動くより、最初に止まるほうが親切です。MSVC では `__cplusplus` ではなく `_MSVC_LANG` で言語のバージョンを確かめるのが確実です。
- **ビルド構成のマクロ。** [第2章](chapter02.md)の `Common.props` で定義した `GMEM_CONFIG_*` を受け取ります。定義されていない場合（ライブラリを別のプロジェクトに組み込んだ場合など）は、`_DEBUG` から決めます。3つのうち1つだけが 1 になっていることをコンパイル時に確かめます。
- **機能のスイッチ。** `GMEM_ENABLE_ASSERTS` のような機能ごとのスイッチを、ビルド構成から決めます。ビルド構成と機能を直接結びつけず、間にスイッチを挟んでおくと、「Release だけどアサートを有効にしたい」といった調整がコンパイラオプション1つでできます。

### アサート `Assert.h`

アサートは、「この条件は必ず成り立つはず」というプログラマの前提を確かめる仕組みです。アロケータでは、二重解放、他のアロケータのポインタの解放、アライメントの指定ミスといった**使い方の誤り**をアサートで検出します。

標準の `assert` マクロもありますが、ゲーム開発では次の理由で独自のアサートを作るのが一般的です。

- 失敗したときの動作を変えたい（デバッガで止める、ログを送る、テストで記録する）
- メッセージを付けたい
- Release 以外の最適化ビルド（本書の Profile 構成）でも有効にしたい

**`Allocators/include/gmem/Assert.h`**（新規）

```cpp
#pragma once

#include "gmem/Config.h"

#include <cstdlib>
#include <source_location>
#include <utility>

namespace gmem {

// アサートに失敗したときの情報
struct AssertInfo
{
    const char* expression; // 失敗した条件式（文字列）
    const char* message;    // 追加のメッセージ（なければ nullptr）
    std::source_location location;
};

// アサートに失敗した後の動作
enum class AssertAction
{
    Break,    // デバッガで停止する（停止した後は続行できる）
    Abort,    // プログラムを異常終了させる
    Continue, // 何もせずに続行する（テストで使う）
};

// アサートに失敗したときに呼ばれる関数
using AssertHandler = AssertAction (*)(const AssertInfo& info);

// 標準のハンドラ：標準エラー出力にメッセージを書き、
// デバッガが接続されていれば Break、いなければ Abort を返す。
AssertAction DefaultAssertHandler(const AssertInfo& info);

// ハンドラを差し替え、以前のハンドラを返す。nullptr を渡すと標準のハンドラに戻る。
AssertHandler SetAssertHandler(AssertHandler handler) noexcept;
[[nodiscard]] AssertHandler GetAssertHandler() noexcept;

namespace detail {

// アサートの失敗を処理する。デバッガで停止すべきなら true を返す。
// 失敗はまれなので、呼び出し側のコードを小さく保つためにインライン展開させない。
GMEM_NOINLINE bool HandleAssertFailure(const char* expression, const char* message,
                                       std::source_location location);

// GMEM_ASSERT(expr) と GMEM_ASSERT(expr, "message") の両方を受け付けるための関数
constexpr const char* AssertMessage() noexcept
{
    return nullptr;
}
constexpr const char* AssertMessage(const char* message) noexcept
{
    return message;
}

} // namespace detail
} // namespace gmem

//------------------------------------------------------------------------------
// GMEM_ASSERT(expr)            条件が偽ならアサートに失敗する
// GMEM_ASSERT(expr, "message") メッセージ付き
//
// アサートが無効なビルドでは、式は評価されない（sizeof の中に置くだけ）。
// それでも式の中の変数は「使われた」ことになるので、未使用変数の警告は出ない。
//------------------------------------------------------------------------------

#if GMEM_ENABLE_ASSERTS

#define GMEM_ASSERT(expr, ...)                                                                 \
    do                                                                                         \
    {                                                                                          \
        if (!(expr)) [[unlikely]]                                                              \
        {                                                                                      \
            if (::gmem::detail::HandleAssertFailure(#expr,                                     \
                                                    ::gmem::detail::AssertMessage(__VA_ARGS__), \
                                                    std::source_location::current()))          \
            {                                                                                  \
                GMEM_DEBUG_BREAK();                                                            \
            }                                                                                  \
        }                                                                                      \
    } while (false)

#else

#define GMEM_ASSERT(expr, ...) \
    do                         \
    {                          \
        (void)sizeof(expr);    \
    } while (false)

#endif

//------------------------------------------------------------------------------
// GMEM_ASSUME(expr)
//   アサートが有効なビルドでは GMEM_ASSERT として確かめ、
//   無効なビルドでは [[assume]] としてコンパイラの最適化のヒントにする。
//   式が偽になると未定義動作なので、確実に成り立つ条件にだけ使う。
//
// GMEM_UNREACHABLE()
//   到達しないはずの場所に置く。
//------------------------------------------------------------------------------

#if GMEM_ENABLE_ASSERTS
#define GMEM_ASSUME(expr) GMEM_ASSERT(expr)
#define GMEM_UNREACHABLE()                                         \
    do                                                             \
    {                                                              \
        GMEM_ASSERT(false, "到達しないはずのコードに到達しました"); \
        std::abort();                                              \
    } while (false)
#else
#define GMEM_ASSUME(expr) [[assume(expr)]]
#define GMEM_UNREACHABLE() std::unreachable()
#endif
```


**`Allocators/src/Assert.cpp`**（新規）

```cpp
#include "gmem/Assert.h"

#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace gmem {
namespace {

std::atomic<AssertHandler> g_assertHandler{&DefaultAssertHandler};

} // namespace

AssertAction DefaultAssertHandler(const AssertInfo& info)
{
    std::fprintf(stderr, "%s(%u): アサートに失敗しました: %s\n", info.location.file_name(),
                 static_cast<unsigned>(info.location.line()), info.expression);
    if (info.message != nullptr)
    {
        std::fprintf(stderr, "  メッセージ: %s\n", info.message);
    }
    std::fprintf(stderr, "  関数: %s\n", info.location.function_name());
    std::fflush(stderr);

    return ::IsDebuggerPresent() ? AssertAction::Break : AssertAction::Abort;
}

AssertHandler SetAssertHandler(AssertHandler handler) noexcept
{
    if (handler == nullptr)
    {
        handler = &DefaultAssertHandler;
    }
    return g_assertHandler.exchange(handler);
}

AssertHandler GetAssertHandler() noexcept
{
    return g_assertHandler.load();
}

namespace detail {

bool HandleAssertFailure(const char* expression, const char* message, std::source_location location)
{
    const AssertInfo info{expression, message, location};
    switch (GetAssertHandler()(info))
    {
    case AssertAction::Break:
        return true;
    case AssertAction::Continue:
        return false;
    case AssertAction::Abort:
    default:
        std::abort();
    }
}

} // namespace detail
} // namespace gmem
```


設計のポイントを説明します。

**`std::source_location`（C++20）。** 従来は `__FILE__` と `__LINE__` マクロでファイル名と行番号を取っていました。`std::source_location::current()` を使うと、ファイル名、行番号、関数名をまとめて1つのオブジェクトとして渡せます。

**ハンドラの差し替え。** アサートに失敗したときの処理を、関数ポインタで差し替えられるようにしました。ハンドラは「次にどうするか」を `AssertAction` で返します。

- `Break`：デバッガで停止する。`__debugbreak()` はマクロの中で呼ぶので、デバッガはアサートを書いた行で止まります。関数の中で呼ぶと、ハンドラの中で止まってしまい、呼び出し元まで戻る手間がかかります。
- `Abort`：`std::abort()` でプログラムを止める。
- `Continue`：何もせずに続ける。テストでアサートが失敗することを確かめるために使います。

標準のハンドラは、デバッガが接続されていれば `Break`、いなければ `Abort` を返します。ハンドラを保存する変数は `std::atomic` にして、複数のスレッドから読んでも安全にしました。

**`[[unlikely]]` と `GMEM_NOINLINE`。** アサートの失敗はまれです。`[[unlikely]]` で「この分岐はめったに通らない」とコンパイラに伝え、失敗を処理する関数をインライン展開させないことで、正常な経路のコードを小さく速く保ちます。

**メッセージは省略できる。** `GMEM_ASSERT(expr)` と `GMEM_ASSERT(expr, "メッセージ")` の両方の書き方ができます。可変長引数 `__VA_ARGS__` を `AssertMessage()` 関数に渡し、引数がなければ `nullptr`、あれば文字列を返すようにオーバーロードで振り分けています。

**無効なときは `sizeof` の中に置く。** アサートが無効なビルドで `GMEM_ASSERT` を空にすると、アサートの中でしか使っていない変数に対して「変数が使われていない」という警告が出ます。`/WX` の設定ではこれがエラーになります。`(void)sizeof(expr)` と書くと、式は評価されません（実行時のコストはゼロ）が、変数は使われたことになります。

### `GMEM_ASSUME` と `GMEM_UNREACHABLE`

C++23 では `[[assume(expr)]]` 属性が追加されました。「この式は必ず真になる」とコンパイラに伝え、その前提で最適化させるものです。たとえば「`divisor` は必ず正」と伝えれば、コンパイラは負の数のための処理を省けます。

ただし、`[[assume]]` の式が実際には偽だった場合は**未定義動作**です。そこで `GMEM_ASSUME` は、アサートが有効なビルドでは普通のアサートとして条件を確かめ、無効なビルド（Release）でだけ `[[assume]]` になるようにしました。開発中は前提が正しいかを確かめ、製品では最適化に使う、という使い分けです。

`GMEM_UNREACHABLE()` も同じ考え方です。Release では C++23 の `std::unreachable()` になり、コンパイラはその場所に到達しない前提で最適化します。アサートが有効なビルドでは、アサートに失敗してから `std::abort()` で止まります。

## 4.4 アライメントの計算 `Alignment.h`

[第3章](chapter03.md)で説明したアライメントの計算を、ライブラリの関数として実装します。

**`Allocators/include/gmem/Alignment.h`**（新規）

```cpp
#pragma once

#include "gmem/Assert.h"

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>

namespace gmem {

// アライメントを指定しないときの既定値。malloc や operator new と同じ 16 バイト。
inline constexpr std::size_t kDefaultAlignment = __STDCPP_DEFAULT_NEW_ALIGNMENT__;

// キャッシュラインの大きさ（x64 では 64 バイト）
inline constexpr std::size_t kCacheLineSize = std::hardware_destructive_interference_size;

//------------------------------------------------------------------------------
// 整数のアライメント
//------------------------------------------------------------------------------

// value が 2 のべき乗（1, 2, 4, 8, ...）なら true。0 は 2 のべき乗ではない。
[[nodiscard]] constexpr bool IsPowerOfTwo(std::size_t value) noexcept
{
    return std::has_single_bit(value);
}

// 整数版をテンプレートにしているのは、後で定義するポインタ版との曖昧さを避けるため。
// 引数が std::size_t だと、AlignUp(0, 16) の 0 がヌルポインタにも変換できてしまい、
// どちらを呼ぶか決められなくなる。テンプレートなら整数がそのまま T に一致する。

// value を alignment の倍数に切り上げる。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr T AlignUp(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    const auto mask = static_cast<T>(alignment - 1);
    return static_cast<T>((value + mask) & ~mask);
}

// value を alignment の倍数に切り下げる。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr T AlignDown(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    return static_cast<T>(value & ~static_cast<T>(alignment - 1));
}

// value が alignment の倍数なら true。alignment は 2 のべき乗であること。
template <std::integral T>
[[nodiscard]] constexpr bool IsAligned(T value, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
    return (value & static_cast<T>(alignment - 1)) == 0;
}

//------------------------------------------------------------------------------
// ポインタのアライメント
//
// アドレスの計算は整数（std::uintptr_t）で行うが、新しいポインタは元のポインタに
// バイト数を足して作る。整数からポインタに戻す（reinterpret_cast）よりも、
// コンパイラや解析ツールにとって「どのメモリを指すポインタか」が明確になる。
//------------------------------------------------------------------------------

[[nodiscard]] inline std::uintptr_t ToAddress(const void* ptr) noexcept
{
    return reinterpret_cast<std::uintptr_t>(ptr);
}

// ptr を alignment に合わせるために必要なバイト数（0 以上 alignment 未満）
[[nodiscard]] inline std::size_t AlignmentPadding(const void* ptr, std::size_t alignment) noexcept
{
    const std::uintptr_t address = ToAddress(ptr);
    return AlignUp(address, alignment) - address;
}

[[nodiscard]] inline bool IsAligned(const void* ptr, std::size_t alignment) noexcept
{
    return IsAligned(ToAddress(ptr), alignment);
}

[[nodiscard]] inline std::byte* AlignUp(std::byte* ptr, std::size_t alignment) noexcept
{
    return ptr + AlignmentPadding(ptr, alignment);
}

[[nodiscard]] inline void* AlignUp(void* ptr, std::size_t alignment) noexcept
{
    return AlignUp(static_cast<std::byte*>(ptr), alignment);
}

//------------------------------------------------------------------------------
// ポインタ演算
//------------------------------------------------------------------------------

// ptr から bytes バイト進めたポインタ
[[nodiscard]] inline std::byte* PtrAdd(void* ptr, std::size_t bytes) noexcept
{
    return static_cast<std::byte*>(ptr) + bytes;
}

[[nodiscard]] inline const std::byte* PtrAdd(const void* ptr, std::size_t bytes) noexcept
{
    return static_cast<const std::byte*>(ptr) + bytes;
}

// last - first のバイト数
[[nodiscard]] inline std::ptrdiff_t PtrDiff(const void* last, const void* first) noexcept
{
    return static_cast<const std::byte*>(last) - static_cast<const std::byte*>(first);
}

// ptr が [begin, begin + size) の範囲にあれば true
[[nodiscard]] inline bool IsInRange(const void* ptr, const void* begin, std::size_t size) noexcept
{
    const std::uintptr_t address = ToAddress(ptr);
    const std::uintptr_t first = ToAddress(begin);
    return address >= first && address - first < size;
}

} // namespace gmem
```


### 定数

`kDefaultAlignment` は、アライメントを指定しないときの既定値です。第3章で確かめたように、MSVC の `alignof(std::max_align_t)` は 8 ですが、`malloc` と `operator new` は 16 バイト境界のメモリを返します。本書のアロケータもこれに合わせて 16 にします。`__STDCPP_DEFAULT_NEW_ALIGNMENT__` はこの値を表す標準のマクロです。

`kCacheLineSize` は、スレッド間でデータを分けるときなどに使います。

### `<bit>` の活用

`IsPowerOfTwo` は C++20 の `<bit>` ヘッダの `std::has_single_bit` で実装しました。「立っているビットがちょうど1つ」なら 2 のべき乗です。自分で書くと `value != 0 && (value & (value - 1)) == 0` という式になりますが、標準の関数を使うほうが意図が明確です。`<bit>` には、ほかにも `std::countl_zero`（先頭から続く 0 のビットの数）、`std::bit_ceil`（2 のべき乗への切り上げ）など、アロケータで役立つ関数があります。[第13章](chapter13.md)の TLSF では、これらを多用します。

### 整数版をテンプレートにした理由

`AlignUp` には、整数版とポインタ版があります。最初は整数版を `std::size_t AlignUp(std::size_t, std::size_t)` と書いていましたが、テストで `AlignUp(0, 16)` と書いたところ、次のコンパイルエラーになりました。

```text
error C2668: 'gmem::AlignUp': オーバーロード関数の呼び出しを解決することができません。
```

整数の `0` は、`std::size_t` にも、ヌルポインタ定数として `void*` や `std::byte*` にも変換できるため、どれを呼ぶか決められなくなったのです。整数版を `template <std::integral T>` にすると、`0`（`int`）は変換なしで `T = int` に一致するので、テンプレートが選ばれます。オーバーロードと暗黙の変換が絡むと、こうした落とし穴があることを覚えておきましょう。

### ポインタの計算

ポインタ版の `AlignUp` は、アドレスを整数（`std::uintptr_t`）に変換して必要な詰め物のバイト数を計算し、**元のポインタにそのバイト数を足して**新しいポインタを作ります。

```cpp
return ptr + AlignmentPadding(ptr, alignment);           // 本書の書き方
return reinterpret_cast<std::byte*>(AlignUp(ToAddress(ptr), alignment)); // 避ける書き方
```

どちらも x64 では同じ機械語になりますが、整数からポインタを作り直すと、そのポインタが「どのメモリ領域を指しているか」という情報（ポインタの来歴、provenance）が失われます。コンパイラの最適化や、AddressSanitizer などの解析ツールにとって、来歴がはっきりしているポインタのほうが扱いやすいのです。

`PtrAdd`、`PtrDiff`、`IsInRange` は、アロケータの実装で何度も書くことになるポインタ演算をまとめたものです。`void*` のまま足し算はできないので、`std::byte*` に変換して計算します。`IsInRange` は、アドレスを整数にしてから比較しています。C++ では、同じ配列の中を指していない2つのポインタを `<` で比べた結果は規定されていないためです。

### `std::assume_aligned`

C++20 の `std::assume_aligned<N>(p)` は、「`p` は `N` バイト境界にそろっている」とコンパイラに伝える関数です。SIMD 命令を使うループなどで、アライメントを確かめるコードを省けます。

```cpp
float* data = static_cast<float*>(allocator.Allocate(size, 64));
float* aligned = std::assume_aligned<64>(data); // 64 バイト境界にそろっている前提で最適化される
```

`[[assume]]` と同じく、前提が間違っていれば未定義動作です。アロケータの契約がしっかり守られていて初めて、利用者はこうした最適化を安心して使えます。

### 大きさのリテラル `SizeLiterals.h`

メモリの予算を書くときに、`512 * 1024 * 1024` よりも `512_MiB` と書けるほうが読みやすく、間違いも減ります。ユーザー定義リテラルで用意しておきます。

**`Allocators/include/gmem/SizeLiterals.h`**（新規）

```cpp
#pragma once

#include <cstddef>

// メモリの大きさを読みやすく書くためのリテラル。
//   using namespace gmem::literals;
//   constexpr std::size_t kLevelBudget = 512_MiB;

namespace gmem::literals {

[[nodiscard]] consteval std::size_t operator""_KiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024;
}

[[nodiscard]] consteval std::size_t operator""_MiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024 * 1024;
}

[[nodiscard]] consteval std::size_t operator""_GiB(unsigned long long value) noexcept
{
    return static_cast<std::size_t>(value) * 1024 * 1024 * 1024;
}

} // namespace gmem::literals
```


`consteval` は C++20 のキーワードで、「この関数は必ずコンパイル時に評価される」ことを表します。リテラルの計算に実行時のコストがかからないことが保証されます。

## 4.5 エラー処理の方針

### 3種類の失敗

アロケータに関わる失敗は、性質によって3種類に分けられます。それぞれ扱い方を変えます。

| 失敗の種類 | 例 | 扱い方 |
|---|---|---|
| **プログラムの誤り** | 二重解放、アライメントが 2 のべき乗でない、他のアロケータのポインタを解放 | アサート。開発中に見つけて直す |
| **確保の失敗** | アロケータの容量が足りない | `Allocate` が `nullptr` を返す |
| **初期化・システムの失敗** | OS がアドレス空間を予約できない、引数の組み合わせが不正 | `std::expected` でエラーの理由を返す |

**確保の失敗を `nullptr` で表す理由。** `Allocate` はゲームの実行中に何万回も呼ばれます。例外は、投げられたときのコストが大きく予測できないうえ、多くのゲームエンジンでは例外そのものを無効にしています。`std::expected<void*, MemoryError>` を返す方法もありますが、確保の失敗の理由はほぼ「容量不足」の1つしかないので、`nullptr` で十分です。呼び出し側は `nullptr` を確かめ、予算超過として扱います。

**初期化の失敗を `std::expected` で表す理由。** 起動時の初期化（第5章の `MemoryArena` など）は、失敗の理由がいくつもあり、理由によって対処が変わります。C++23 の `std::expected<T, E>` は「成功なら `T` の値、失敗なら `E` のエラー」を持つ型で、エラーコードと戻り値を1つにまとめて返せます。

```cpp
MemoryResult<VirtualMemory> memory = VirtualMemory::Reserve(8_GiB);
if (!memory)
{
    Log("予約に失敗しました: {}", ToString(memory.error()));
    return;
}
```

### エラーの型 `MemoryError.h`

**`Allocators/include/gmem/MemoryError.h`**（新規）

```cpp
#pragma once

#include <cstdint>
#include <expected>
#include <string_view>

namespace gmem {

// 初期化や OS の呼び出しなど、失敗の理由を呼び出し側に伝えたい処理のエラー
enum class MemoryError : std::uint8_t
{
    InvalidArgument,   // 引数が不正（大きさが 0、アライメントが 2 のべき乗でない など）
    OutOfMemory,       // メモリ（コミットできる量）が足りない
    OutOfAddressSpace, // 予約したアドレス空間が足りない
    LimitExceeded,     // 個数などの上限を超えた
    SystemCallFailed,  // OS の呼び出しが、上記以外の理由で失敗した
};

[[nodiscard]] constexpr std::string_view ToString(MemoryError error) noexcept
{
    switch (error)
    {
    case MemoryError::InvalidArgument:
        return "InvalidArgument";
    case MemoryError::OutOfMemory:
        return "OutOfMemory";
    case MemoryError::OutOfAddressSpace:
        return "OutOfAddressSpace";
    case MemoryError::LimitExceeded:
        return "LimitExceeded";
    case MemoryError::SystemCallFailed:
        return "SystemCallFailed";
    }
    return "Unknown";
}

// 成功なら T、失敗なら MemoryError を持つ結果の型
template <class T>
using MemoryResult = std::expected<T, MemoryError>;

} // namespace gmem
```


エラーの種類は、呼び出し側の対処が変わる単位で分けました。`OutOfMemory`（物理メモリが足りない）と `OutOfAddressSpace`（予約したアドレス空間が足りない）を分けているのは、前者は「他のものを解放する」、後者は「予約の大きさを見直す」という、違う対処が必要になるからです。

## 4.6 `Allocator` concept と `IAllocator`

いよいよ共通インターフェースです。

**`Allocators/include/gmem/Allocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"

#include <concepts>
#include <cstddef>
#include <string_view>

namespace gmem {

//------------------------------------------------------------------------------
// アロケータの契約（本書のすべてのアロケータが守る約束）
//
// void* Allocate(std::size_t size, std::size_t alignment) noexcept
//   - alignment は 2 のべき乗であること（違反はアサート）
//   - 成功すると、alignment の倍数のアドレスから size バイト以上使えるメモリを返す
//   - 失敗すると nullptr を返す。例外は投げず、プログラムも止めない
//   - size が 0 のときは nullptr を返してもよい
//
// void Deallocate(void* ptr) noexcept
//   - ptr は同じアロケータの Allocate が返したもので、まだ解放していないこと
//   - nullptr を渡すと何もしない
//   - 個別の解放ができないアロケータ（リニアなど）では何もしない
//------------------------------------------------------------------------------

template <class A>
concept Allocator = requires(A& allocator, std::size_t size, std::size_t alignment, void* ptr) {
    { allocator.Allocate(size, alignment) } noexcept -> std::same_as<void*>;
    { allocator.Deallocate(ptr) } noexcept -> std::same_as<void>;
};

// ポインタが自分の管理するメモリかどうかを答えられるアロケータ
template <class A>
concept OwningAllocator = Allocator<A> && requires(const A& allocator, const void* ptr) {
    { allocator.Owns(ptr) } noexcept -> std::same_as<bool>;
};

// 確保したメモリを一度にすべて解放できるアロケータ
template <class A>
concept ResettableAllocator = Allocator<A> && requires(A& allocator) {
    { allocator.Reset() } noexcept -> std::same_as<void>;
};

//------------------------------------------------------------------------------
// IAllocator
//   実行時にアロケータを差し替えたい場面のための抽象インターフェース。
//   公開関数は非仮想で、実装は protected な仮想関数（Do...）で行う（NVI イディオム）。
//------------------------------------------------------------------------------

class IAllocator
{
public:
    IAllocator(const IAllocator&) = delete;
    IAllocator& operator=(const IAllocator&) = delete;
    virtual ~IAllocator() = default;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        return DoAllocate(size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr != nullptr)
        {
            DoDeallocate(ptr);
        }
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return DoOwns(ptr);
    }

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

protected:
    explicit IAllocator(std::string_view name) noexcept : m_name(name) {}

    virtual void* DoAllocate(std::size_t size, std::size_t alignment) noexcept = 0;
    virtual void DoDeallocate(void* ptr) noexcept = 0;
    virtual bool DoOwns(const void* ptr) const noexcept = 0;

private:
    std::string_view m_name; // 文字列リテラルなど、アロケータより長く生きる文字列を渡すこと
};

//------------------------------------------------------------------------------
// AllocatorAdapter<A>
//   concept を満たす具体的なアロケータを、IAllocator として使えるようにする。
//   アロケータ本体は所有せず、参照するだけ。
//------------------------------------------------------------------------------

template <Allocator A>
class AllocatorAdapter final : public IAllocator
{
public:
    AllocatorAdapter(A& allocator, std::string_view name) noexcept : IAllocator(name), m_allocator(&allocator) {}

    [[nodiscard]] A& Get() const noexcept
    {
        return *m_allocator;
    }

protected:
    void* DoAllocate(std::size_t size, std::size_t alignment) noexcept override
    {
        return m_allocator->Allocate(size, alignment);
    }

    void DoDeallocate(void* ptr) noexcept override
    {
        m_allocator->Deallocate(ptr);
    }

    bool DoOwns(const void* ptr) const noexcept override
    {
        if constexpr (OwningAllocator<A>)
        {
            return m_allocator->Owns(ptr);
        }
        else
        {
            return false;
        }
    }

private:
    A* m_allocator;
};

// IAllocator 自身も Allocator concept を満たす
static_assert(OwningAllocator<IAllocator>);

} // namespace gmem
```


### アロケータの契約

ファイルの先頭のコメントに、すべてのアロケータが守る契約を書きました。重要なのは次の点です。

- `Allocate(size, alignment)` は、`alignment` の倍数のアドレスから `size` バイト以上のメモリを返す
- 失敗したら `nullptr` を返す。例外を投げず、プログラムも止めない
- `Deallocate(nullptr)` は何もしない（`free(nullptr)` と同じ）
- どちらも `noexcept`

`Deallocate` にサイズを渡さない設計にしました。標準の `std::allocator` や `std::pmr::memory_resource` はサイズを受け取りますが、ゲームのコードでは、基底クラスのポインタから派生クラスのオブジェクトを解放する場面などで、正確なサイズが分からないことがあります。サイズが必要なアロケータは、自分でブロックのヘッダなどに記録します。

### concept

C++20 の concept は、テンプレートの引数が満たすべき条件に名前を付けたものです。`requires` 式の中に、その型でできるはずの操作を並べます。

```cpp
{ allocator.Allocate(size, alignment) } noexcept -> std::same_as<void*>;
```

この1行は、「`allocator.Allocate(size, alignment)` という式が書けて、その式は `noexcept` で、結果の型は `void*` である」という条件を表します。`noexcept` まで条件に含めることで、例外を投げうるアロケータを型のレベルで弾けます。

`Allocator` が基本の条件で、`OwningAllocator`（ポインタの持ち主かを答えられる）と `ResettableAllocator`（一括解放できる）は追加の能力を表します。テンプレートの中では、`if constexpr (OwningAllocator<A>)` のように、能力に応じて処理を変えられます。

concept を使うと、条件を満たさない型を渡したときのエラーメッセージも分かりやすくなります。

```cpp
template <gmem::Allocator A>
class Pool { /* ... */ };

Pool<int> pool; // エラー: 'int' は制約 'gmem::Allocator' を満たしていません
```

### `IAllocator` と NVI イディオム

`IAllocator` は、実行時に差し替えるための抽象クラスです。公開している `Allocate` / `Deallocate` / `Owns` は**仮想関数ではなく**、内部で `protected` な仮想関数 `DoAllocate` などを呼びます。この形を NVI（Non-Virtual Interface）イディオムと呼びます。

NVI にした理由は2つあります。

1. **共通の前処理を1か所にまとめられる。** アライメントの確認や、`Deallocate(nullptr)` を何もせずに返す処理を基底クラスに書いておけば、派生クラスで書き忘れることがありません。
2. **デフォルト引数を安全に使える。** 仮想関数のデフォルト引数は、呼び出したポインタの**静的な型**で決まるという分かりにくい規則があります。基底クラスと派生クラスで違う値を書くと、呼び方によって結果が変わってしまいます。非仮想関数にデフォルト引数を付ければ、この問題は起きません。

`IAllocator` 自身も `Allocator` concept を満たします。ファイルの最後の `static_assert` で、これをコンパイル時に確かめています。つまり、テンプレートのコードに具体的なアロケータを渡すことも、`IAllocator` を渡すこともできます。

名前は `std::string_view` で持ちます。文字列をコピーしないので、アロケータの中でメモリを確保せずに済みます。そのかわり、渡す文字列はアロケータより長く生きる必要があります。通常は文字列リテラルを渡します。

### `AllocatorAdapter`

`AllocatorAdapter<A>` は、具体的なアロケータを `IAllocator` として使えるようにするクラスです。テンプレート引数に `template <Allocator A>` と制約を付けているので、契約を満たさないクラスは渡せません。

```cpp
gmem::LinearAllocator linear(/* ... */);                       // 第7章で作る
gmem::AllocatorAdapter adapter(linear, "RenderFrame");        // IAllocator として包む
renderer.SetAllocator(adapter);                               // IAllocator& を受け取る関数に渡す
```

`AllocatorAdapter adapter(linear, ...)` のように、テンプレート引数を書かずに済むのは、C++17 のクラステンプレートの引数推論（CTAD）のおかげです。

`DoOwns` では、`if constexpr` を使って、包んでいるアロケータが `Owns` を持っているかどうかで処理を変えています。持っていなければ常に `false` を返します。

## 4.7 テスト

### プロジェクトへの追加

新しいファイルをプロジェクトに追加します。

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -31,13 +31,20 @@
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
   <ImportGroup Label="PropertySheets">
     <Import Project="$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props" Condition="exists('$(UserRootDir)\Microsoft.Cpp.$(Platform).user.props')" Label="LocalAppDataPlatform" />
     <Import Project="..\Build\Common.props" />
   </ImportGroup>
   <ItemGroup>
+    <ClInclude Include="include\gmem\Alignment.h" />
+    <ClInclude Include="include\gmem\Allocator.h" />
+    <ClInclude Include="include\gmem\Assert.h" />
+    <ClInclude Include="include\gmem\Config.h" />
+    <ClInclude Include="include\gmem\MemoryError.h" />
+    <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\Version.h" />
   </ItemGroup>
   <ItemGroup>
+    <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\Version.cpp" />
   </ItemGroup>
   <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
 </Project>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -36,12 +36,15 @@
   <ItemDefinitionGroup>
     <Link>
       <SubSystem>Console</SubSystem>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
+    <ClCompile Include="AlignmentTests.cpp" />
+    <ClCompile Include="AllocatorTests.cpp" />
+    <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="VersionTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
```


### アライメントのテスト

**`Tests/AlignmentTests.cpp`**（新規）

```cpp
#include "gmem/Alignment.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstddef>

using namespace gmem;
using namespace gmem::literals;

//------------------------------------------------------------------------------
// constexpr 関数はコンパイル時にも確かめる
//------------------------------------------------------------------------------

static_assert(!IsPowerOfTwo(0));
static_assert(IsPowerOfTwo(1));
static_assert(IsPowerOfTwo(64));
static_assert(!IsPowerOfTwo(96));

static_assert(AlignUp(0, 16) == 0);
static_assert(AlignUp(1, 16) == 16);
static_assert(AlignUp(16, 16) == 16);
static_assert(AlignUp(17, 16) == 32);
static_assert(AlignDown(31, 16) == 16);
static_assert(IsAligned(std::size_t{48}, 16));
static_assert(!IsAligned(std::size_t{40}, 16));

static_assert(4_KiB == 4096);
static_assert(2_MiB == 2 * 1024 * 1024);
static_assert(1_GiB == std::size_t{1} << 30);

static_assert(kDefaultAlignment == 16);
static_assert(kCacheLineSize == 64);

//------------------------------------------------------------------------------
// 実行時のテスト
//------------------------------------------------------------------------------

TEST(AlignmentTest, AlignUpWorksForAllPowersOfTwo)
{
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2)
    {
        for (std::size_t value = 0; value < 3 * alignment; ++value)
        {
            const std::size_t aligned = AlignUp(value, alignment);
            EXPECT_TRUE(IsAligned(aligned, alignment));
            EXPECT_GE(aligned, value);
            EXPECT_LT(aligned - value, alignment);
        }
    }
}

TEST(AlignmentTest, AlignDownWorksForAllPowersOfTwo)
{
    for (std::size_t alignment = 1; alignment <= 4096; alignment *= 2)
    {
        for (std::size_t value = 0; value < 3 * alignment; ++value)
        {
            const std::size_t aligned = AlignDown(value, alignment);
            EXPECT_TRUE(IsAligned(aligned, alignment));
            EXPECT_LE(aligned, value);
            EXPECT_LT(value - aligned, alignment);
        }
    }
}

TEST(AlignmentTest, PointerAlignUp)
{
    alignas(64) std::byte buffer[256];

    for (std::size_t offset = 0; offset < 64; ++offset)
    {
        std::byte* p = buffer + offset;
        std::byte* aligned = AlignUp(p, 32);

        EXPECT_TRUE(IsAligned(aligned, 32));
        EXPECT_EQ(static_cast<std::size_t>(aligned - p), AlignmentPadding(p, 32));
        EXPECT_LT(AlignmentPadding(p, 32), 32u);
    }
}

TEST(AlignmentTest, AlreadyAlignedPointerIsUnchanged)
{
    alignas(64) std::byte buffer[64];
    EXPECT_EQ(AlignUp(buffer, 64), buffer);
    EXPECT_EQ(AlignmentPadding(buffer, 64), 0u);

    void* voidPtr = buffer;
    EXPECT_EQ(AlignUp(voidPtr, 16), voidPtr);
}

TEST(AlignmentTest, PtrAddAndPtrDiff)
{
    std::byte buffer[100];
    std::byte* p = PtrAdd(buffer, 40);

    EXPECT_EQ(p, buffer + 40);
    EXPECT_EQ(PtrDiff(p, buffer), 40);
    EXPECT_EQ(PtrDiff(buffer, p), -40);
}

TEST(AlignmentTest, IsInRange)
{
    std::byte buffer[100];

    EXPECT_TRUE(IsInRange(buffer, buffer, 100));
    EXPECT_TRUE(IsInRange(buffer + 99, buffer, 100));
    EXPECT_FALSE(IsInRange(buffer + 100, buffer, 100)); // 終端は範囲外
    EXPECT_FALSE(IsInRange(buffer - 1, buffer, 100));
    EXPECT_FALSE(IsInRange(buffer, buffer, 0));
}
```


`constexpr` 関数は、`static_assert` でコンパイル時にもテストできます。コンパイル時のテストは、テストを実行しなくてもビルドの時点で結果が分かります。また、`constexpr` 関数の評価中に未定義動作があるとコンパイルエラーになるので、実行時のテストより厳しいチェックになります。

実行時のテストでは、1 から 4096 までのすべての 2 のべき乗について、`AlignUp` と `AlignDown` の性質（結果がそろっている、元の値との差がアライメント未満）を網羅的に確かめています。アライメントの計算はすべてのアロケータの土台なので、徹底的にテストしておきます。

### アサートのテスト

**`Tests/AssertTests.cpp`**（新規）

```cpp
#include "gmem/Alignment.h"
#include "gmem/Assert.h"

#include <gtest/gtest.h>

#include <string>

namespace {

// アサートの失敗を記録するだけのハンドラ
struct RecordedAssert
{
    int count = 0;
    std::string expression;
    std::string message;
    unsigned line = 0;
};

RecordedAssert g_recorded;

gmem::AssertAction RecordingHandler(const gmem::AssertInfo& info)
{
    ++g_recorded.count;
    g_recorded.expression = info.expression;
    g_recorded.message = info.message != nullptr ? info.message : "";
    g_recorded.line = static_cast<unsigned>(info.location.line());
    return gmem::AssertAction::Continue;
}

// テストの間だけハンドラを差し替える
class AssertTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
#if !GMEM_ENABLE_ASSERTS
        GTEST_SKIP() << "この構成ではアサートが無効です";
#endif
        g_recorded = {};
        m_previous = gmem::SetAssertHandler(&RecordingHandler);
    }

    void TearDown() override
    {
        gmem::SetAssertHandler(m_previous);
    }

private:
    gmem::AssertHandler m_previous = nullptr;
};

} // namespace

TEST_F(AssertTest, PassingAssertDoesNothing)
{
    GMEM_ASSERT(1 + 1 == 2);
    EXPECT_EQ(g_recorded.count, 0);
}

TEST_F(AssertTest, FailingAssertCallsHandler)
{
    const unsigned expectedLine = __LINE__ + 1;
    GMEM_ASSERT(1 + 1 == 3);

    EXPECT_EQ(g_recorded.count, 1);
    EXPECT_EQ(g_recorded.expression, "1 + 1 == 3");
    EXPECT_EQ(g_recorded.message, "");
    EXPECT_EQ(g_recorded.line, expectedLine);
}

TEST_F(AssertTest, FailingAssertWithMessage)
{
    GMEM_ASSERT(false, "メッセージ付き");

    EXPECT_EQ(g_recorded.count, 1);
    EXPECT_EQ(g_recorded.message, "メッセージ付き");
}

TEST_F(AssertTest, AlignUpAssertsOnNonPowerOfTwo)
{
    [[maybe_unused]] const auto result = gmem::AlignUp(10, 3);
    EXPECT_EQ(g_recorded.count, 1);
}

namespace {

int DivideByPositive(int value, int divisor)
{
    GMEM_ASSUME(divisor > 0);
    return value / divisor;
}

enum class Shape
{
    Circle,
    Square,
};

const char* ShapeName(Shape shape)
{
    switch (shape)
    {
    case Shape::Circle:
        return "Circle";
    case Shape::Square:
        return "Square";
    }
    GMEM_UNREACHABLE();
}

} // namespace

TEST(AssumeTest, AssumeAndUnreachableCompileInEveryConfiguration)
{
    EXPECT_EQ(DivideByPositive(10, 2), 5);
    EXPECT_STREQ(ShapeName(Shape::Square), "Square");
}

TEST(AssertHandlerTest, SetNullRestoresDefaultHandler)
{
    const gmem::AssertHandler previous = gmem::SetAssertHandler(&RecordingHandler);
    EXPECT_EQ(gmem::GetAssertHandler(), &RecordingHandler);

    gmem::SetAssertHandler(nullptr);
    EXPECT_EQ(gmem::GetAssertHandler(), &gmem::DefaultAssertHandler);

    gmem::SetAssertHandler(previous);
}
```


`AssertTest` フィクスチャでは、`SetUp` でアサートのハンドラを記録用のものに差し替え、`TearDown` で元に戻しています。記録用のハンドラは `Continue` を返すので、アサートに失敗してもテストは続行し、失敗した回数、式、メッセージ、行番号を確かめられます。

アサートが無効な Release 構成では、これらのテストは `GTEST_SKIP()` で飛ばします。

`AssumeTest` は、`GMEM_ASSUME` と `GMEM_UNREACHABLE` がすべての構成でコンパイルでき、正しく動くことを確かめます。`ShapeName` 関数では、`switch` ですべての列挙値を処理した後に `GMEM_UNREACHABLE()` を置いています。これがないと、コンパイラは「すべての経路で値を返していない」という警告を出します。

### インターフェースのテスト

**`Tests/AllocatorTests.cpp`**（新規）

```cpp
#include "gmem/Allocator.h"
#include "gmem/MemoryError.h"

#include <gtest/gtest.h>

#include <cstddef>

namespace {

//------------------------------------------------------------------------------
// concept の確認用の型
//------------------------------------------------------------------------------

// 最小限の Allocator（固定のバッファから1回だけ確保できる）
class OneShotAllocator
{
public:
    void* Allocate(std::size_t size, std::size_t alignment = gmem::kDefaultAlignment) noexcept
    {
        ++allocateCount;
        void* p = gmem::AlignUp(m_buffer, alignment);
        const auto offset = static_cast<std::size_t>(gmem::PtrDiff(p, m_buffer));
        if (m_used || offset + size > sizeof(m_buffer))
        {
            return nullptr;
        }
        m_used = true;
        return p;
    }

    void Deallocate(void* ptr) noexcept
    {
        ++deallocateCount;
        if (ptr != nullptr)
        {
            m_used = false;
        }
    }

    bool Owns(const void* ptr) const noexcept
    {
        return gmem::IsInRange(ptr, m_buffer, sizeof(m_buffer));
    }

    void Reset() noexcept
    {
        m_used = false;
    }

    int allocateCount = 0;
    int deallocateCount = 0;

private:
    alignas(64) std::byte m_buffer[256]{};
    bool m_used = false;
};

// Owns も Reset も持たない Allocator
struct MinimalAllocator
{
    void* Allocate(std::size_t, std::size_t) noexcept { return nullptr; }
    void Deallocate(void*) noexcept {}
};

// noexcept でない Allocate は契約違反
struct ThrowingAllocator
{
    void* Allocate(std::size_t, std::size_t) { return nullptr; }
    void Deallocate(void*) noexcept {}
};

// Deallocate がない
struct AllocateOnly
{
    void* Allocate(std::size_t, std::size_t) noexcept { return nullptr; }
};

} // namespace

static_assert(gmem::Allocator<OneShotAllocator>);
static_assert(gmem::OwningAllocator<OneShotAllocator>);
static_assert(gmem::ResettableAllocator<OneShotAllocator>);

static_assert(gmem::Allocator<MinimalAllocator>);
static_assert(!gmem::OwningAllocator<MinimalAllocator>);
static_assert(!gmem::ResettableAllocator<MinimalAllocator>);

static_assert(!gmem::Allocator<ThrowingAllocator>);
static_assert(!gmem::Allocator<AllocateOnly>);

static_assert(gmem::Allocator<gmem::AllocatorAdapter<OneShotAllocator>>);

//------------------------------------------------------------------------------
// AllocatorAdapter
//------------------------------------------------------------------------------

TEST(AllocatorAdapterTest, ForwardsCallsToWrappedAllocator)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");
    gmem::IAllocator& allocator = adapter;

    EXPECT_EQ(allocator.Name(), "OneShot");
    EXPECT_EQ(&adapter.Get(), &concrete);

    void* p = allocator.Allocate(64, 32);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, 32));
    EXPECT_TRUE(allocator.Owns(p));
    EXPECT_EQ(concrete.allocateCount, 1);

    allocator.Deallocate(p);
    EXPECT_EQ(concrete.deallocateCount, 1);
}

TEST(AllocatorAdapterTest, DefaultAlignmentIsSixteen)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    void* p = adapter.Allocate(8);
    ASSERT_NE(p, nullptr);
    EXPECT_TRUE(gmem::IsAligned(p, gmem::kDefaultAlignment));
    adapter.Deallocate(p);
}

TEST(AllocatorAdapterTest, DeallocateNullIsNoOp)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    adapter.Deallocate(nullptr);
    EXPECT_EQ(concrete.deallocateCount, 0); // IAllocator が nullptr を止める
}

TEST(AllocatorAdapterTest, OwnsReturnsFalseWhenNotSupported)
{
    MinimalAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "Minimal");

    int local = 0;
    EXPECT_FALSE(adapter.Owns(&local));
}

TEST(AllocatorAdapterTest, ReturnsNullWhenExhausted)
{
    OneShotAllocator concrete;
    gmem::AllocatorAdapter adapter(concrete, "OneShot");

    void* first = adapter.Allocate(16);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(adapter.Allocate(16), nullptr); // 失敗は nullptr で伝える
    adapter.Deallocate(first);
}

//------------------------------------------------------------------------------
// MemoryError
//------------------------------------------------------------------------------

static_assert(gmem::ToString(gmem::MemoryError::OutOfMemory) == "OutOfMemory");

TEST(MemoryErrorTest, ExpectedCarriesValueOrError)
{
    const gmem::MemoryResult<int> ok = 42;
    ASSERT_TRUE(ok.has_value());
    EXPECT_EQ(*ok, 42);

    const gmem::MemoryResult<int> ng = std::unexpected(gmem::MemoryError::InvalidArgument);
    ASSERT_FALSE(ng.has_value());
    EXPECT_EQ(ng.error(), gmem::MemoryError::InvalidArgument);
    EXPECT_EQ(gmem::ToString(ng.error()), "InvalidArgument");
}
```


concept のテストは `static_assert` で書けます。条件を満たすべき型が満たし、満たすべきでない型（`Allocate` が `noexcept` でない、`Deallocate` がない）が満たさないことを確かめます。

`AllocatorAdapter` のテストには、テスト専用の小さなアロケータ `OneShotAllocator` を使います。256 バイトのバッファから1回だけ確保できるアロケータです。`IAllocator&` 経由で呼び出しが正しく転送されること、`Deallocate(nullptr)` が包んだアロケータまで届かないことなどを確かめています。

### 実行結果

Debug、Profile、Release のすべての構成でビルドしてテストを実行し、すべて成功することを確かめます。

```text
[==========] 28 tests from 8 test suites ran. (3 ms total)
[  PASSED  ] 28 tests.
```

Release 構成では、`AssertTest` の4つのテストが `SKIPPED` と表示されます。

## まとめ

- すべてのアロケータが守る契約を決めた。確保の失敗は `nullptr`、プログラムの誤りはアサート、初期化の失敗は `std::expected` で扱う
- コンパイル時に決める場面のための `Allocator` concept と、実行時に差し替える場面のための `IAllocator` を作り、`AllocatorAdapter` でつないだ
- ハンドラを差し替えられる `GMEM_ASSERT` を作った。`std::source_location` で場所を記録し、C++23 の `[[assume]]` と `std::unreachable` を Release での最適化に使う
- アライメントの計算を `<bit>` で実装した。整数とポインタのオーバーロードの曖昧さに注意する

次章では、いよいよ OS からメモリを確保し、それを各サブシステムに分配する仕組みを作ります。
