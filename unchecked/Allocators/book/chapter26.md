# 第26章 デバッグ支援機能

[← 前章：オブジェクト生成ヘルパとスコープ管理](chapter25.md) ｜ [目次へ戻る](README.md) ｜ [次章：メモリトラッキングとプロファイリング →](chapter27.md)

自前のアロケータには、標準の `malloc` にはない弱点があります。**メモリのバグを見つける道具が効かなくなる**ことです。

Visual Studio のデバッグ版 CRT は、`malloc` で確保したブロックの前後に「立ち入り禁止」のバイトを置き、`free` のときに壊れていないか確かめます。AddressSanitizer（ASan）は、`malloc` と `new` を自分の実装に差し替えて、範囲外へのアクセスや解放した後のアクセスを報告します。どちらも、**`malloc` を通らないメモリ**は見ていません。本書のアロケータは、最初に `VirtualAlloc` で大きな領域をとり、その中を自分で切り分けます。ツールから見れば、その領域は「1つの大きなブロック」です。中のあるブロックが解放済みかどうかは分かりません。

ゲームの開発で一番時間を取られるのは、メモリ破壊のバグです。症状が出るのは、壊した場所から遠く離れた、何フレームも後のことが多いからです。本章では、自前のアロケータに、バグを**壊した瞬間に**見つけるための仕組みを足していきます。

| 節 | 仕組み | 見つけるバグ | コスト |
|---|---|---|---|
| 26.1 | ガードバイト | 範囲外への書き込み（解放のときに検出） | 小 |
| 26.2 | 埋め尽くし | 初期化忘れ、解放した後の読み出し（値で気づく） | 小 |
| 26.3 | 確保した場所の記録 | リーク | 小〜大 |
| 26.4 | ガードページとデコミット | 範囲外のアクセス、解放した後のアクセス（その場で停止） | 非常に大 |
| 26.5 | ASan への手動のポイズニング | 解放した後のアクセス（その場で報告） | ASan のビルドだけ |
| 26.6 | ビルド構成での切り替え | ― | リリースでは 0 |

## 26.1 ガードバイト（境界検査）

最初の道具は、どんなアロケータにもかぶせられるラッパ `DebugAllocator<A>` です。26.1〜26.3節の機能をまとめて持ちます。

**`Allocators/include/gmem/DebugAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Allocator.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <source_location>
#include <type_traits>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// DebugAllocator<A>
//   どんなアロケータにも、デバッグ用の機能を足すラッパ。
//   - ガードバイト：ブロックの前後に決まった値（0xFD）を置き、解放のときに壊れていないか確かめる
//   - 確保した場所の記録：std::source_location で、どのファイルの何行目で確保したかを覚える
//   - リークの検出：生きているブロックをリストにつなぎ、残っているものを報告する
//   - 二重解放の検出：解放したブロックのヘッダに印を付ける
//   管理情報はブロックの前のヘッダに置くので、追加のメモリの確保は一切しない。スレッドセーフではない。
//
//   [Header][前のガード 16][利用者のメモリ ...][後ろのガード 16]
//                          ↑返すポインタ
//------------------------------------------------------------------------------

// 生きているブロックの情報（リークの報告に使う）
struct DebugAllocationInfo
{
    const void* ptr;
    std::size_t size;
    std::uint64_t id; // 何番目の確保か（1 から）
    std::source_location location;
};

template <Allocator A>
class DebugAllocator
{
public:
    static constexpr std::size_t kGuardSize = 16;
    static constexpr std::byte kGuardFill{0xFD}; // MSVC のデバッグ版 CRT と同じ「立ち入り禁止」の値

    template <class... Args>
    explicit DebugAllocator(Args&&... args) : m_allocator(std::forward<Args>(args)...)
    {
    }

    DebugAllocator(const DebugAllocator&) = delete;
    DebugAllocator& operator=(const DebugAllocator&) = delete;

    // location は既定の引数で、呼び出した場所が自動的に入る
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment,
                                 std::source_location location = std::source_location::current()) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        const std::size_t align = alignment > alignof(Header) ? alignment : alignof(Header);
        // 利用者のメモリの前に、ヘッダと前のガードが入る余白をとる（利用者のメモリのアライメントを保つ）
        const std::size_t prefix = AlignUp(sizeof(Header) + kGuardSize, align);
        if (size > SIZE_MAX - prefix - kGuardSize)
        {
            return nullptr;
        }
        auto* base = static_cast<std::byte*>(m_allocator.Allocate(prefix + size + kGuardSize, align));
        if (base == nullptr)
        {
            return nullptr;
        }

        std::byte* user = base + prefix;
        Header* header = HeaderOf(user);
        ::new (header) Header{kLiveMagic, size, prefix, ++m_nextId, location, nullptr, m_live};
        if (m_live != nullptr)
        {
            m_live->prev = header;
        }
        m_live = header;
        ++m_liveCount;

        std::memset(user - kGuardSize, static_cast<int>(kGuardFill), kGuardSize);
        std::memset(user + size, static_cast<int>(kGuardFill), kGuardSize);
        std::memset(user, static_cast<int>(kAllocatedFill), size); // 埋め尽くしは常に行う
        return user;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        auto* user = static_cast<std::byte*>(ptr);
        Header* header = HeaderOf(user);
        if (header->magic != kLiveMagic)
        {
            // 二重解放か、このアロケータのものではないポインタ。何もしない
            ++m_errorCount;
            GMEM_ASSERT(false, header->magic == kFreedMagic ? "二重解放です" : "このアロケータが確保したメモリではありません");
            return;
        }
        if (!CheckGuards(*header))
        {
            ++m_errorCount;
            std::fprintf(stderr, "ガードバイトが壊れています：%s(%u) で確保した %zu バイトのブロック（%llu 番目の確保）\n",
                         header->location.file_name(), static_cast<unsigned>(header->location.line()), header->size,
                         static_cast<unsigned long long>(header->id));
            GMEM_ASSERT(false, "ブロックの範囲の外に書き込まれています（バッファオーバーラン）");
        }

        // 生きているブロックのリストから外す
        if (header->prev != nullptr)
        {
            header->prev->next = header->next;
        }
        else
        {
            m_live = header->next;
        }
        if (header->next != nullptr)
        {
            header->next->prev = header->prev;
        }
        --m_liveCount;

        header->magic = kFreedMagic;
        std::memset(user, static_cast<int>(kFreedFill), header->size);
        m_allocator.Deallocate(user - header->prefix);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        return m_allocator.Owns(ptr);
    }

    // 生きているブロックの数
    [[nodiscard]] std::size_t LiveCount() const noexcept
    {
        return m_liveCount;
    }

    // これまでに検出した誤り（二重解放、ガードバイトの破壊）の数
    [[nodiscard]] std::size_t ErrorCount() const noexcept
    {
        return m_errorCount;
    }

    // 生きているすべてのブロックについて function(info) を呼ぶ（新しい順）
    template <class Function>
    void ForEachLive(Function&& function) const
    {
        for (const Header* header = m_live; header != nullptr; header = header->next)
        {
            function(DebugAllocationInfo{UserOf(header), header->size, header->id, header->location});
        }
    }

    // 生きているすべてのブロックのガードバイトを確かめ、壊れているものの数を返す
    [[nodiscard]] std::size_t CheckAllGuards() const noexcept
    {
        std::size_t corrupted = 0;
        for (const Header* header = m_live; header != nullptr; header = header->next)
        {
            corrupted += CheckGuards(*header) ? 0 : 1;
        }
        return corrupted;
    }

    // 生きているブロック（リーク）を、確保した場所とともに out に書き出す。リークの数を返す
    std::size_t ReportLeaks(std::FILE* out) const
    {
        ForEachLive([out](const DebugAllocationInfo& info) {
            std::fprintf(out, "%s(%u): リーク：%zu バイト（%llu 番目の確保）\n", info.location.file_name(),
                         static_cast<unsigned>(info.location.line()), info.size,
                         static_cast<unsigned long long>(info.id));
        });
        return m_liveCount;
    }

    [[nodiscard]] A& Inner() noexcept
    {
        return m_allocator;
    }

private:
    static constexpr std::uint32_t kLiveMagic = 0xA11C'A7ED;
    static constexpr std::uint32_t kFreedMagic = 0xF4EE'D0FF;

    struct Header
    {
        std::uint32_t magic;
        std::size_t size;
        std::size_t prefix; // ブロックの先頭から利用者のメモリまでのバイト数
        std::uint64_t id;
        std::source_location location;
        Header* prev;
        Header* next;
    };

    static Header* HeaderOf(std::byte* user) noexcept
    {
        return std::launder(reinterpret_cast<Header*>(user - kGuardSize - sizeof(Header)));
    }

    static const std::byte* UserOf(const Header* header) noexcept
    {
        return reinterpret_cast<const std::byte*>(header) + sizeof(Header) + kGuardSize;
    }

    static bool CheckGuards(const Header& header) noexcept
    {
        const std::byte* user = UserOf(&header);
        for (std::size_t i = 0; i < kGuardSize; ++i)
        {
            if (user[-1 - static_cast<std::ptrdiff_t>(i)] != kGuardFill || user[header.size + i] != kGuardFill)
            {
                return false;
            }
        }
        return true;
    }

    A m_allocator;
    Header* m_live = nullptr;
    std::size_t m_liveCount = 0;
    std::size_t m_errorCount = 0;
    std::uint64_t m_nextId = 0;
};

//------------------------------------------------------------------------------
// MaybeDebugAllocator<A>
//   GMEM_ENABLE_DEBUG_ALLOCATOR が有効なら DebugAllocator<A>、無効なら A そのもの。
//   無効な構成では、ラッパの層そのものが消えるので、コストはまったくかからない。
//   どちらも同じ引数で構築でき、Allocate / Deallocate の呼び出し方も同じ。
//------------------------------------------------------------------------------

template <Allocator A>
using MaybeDebugAllocator = std::conditional_t<GMEM_ENABLE_DEBUG_ALLOCATOR, DebugAllocator<A>, A>;

} // namespace gmem
```


### ブロックの配置

`DebugAllocator` は、利用者が求めた大きさに、ヘッダと前後のガードの分を足して、内側のアロケータから確保します。

```text
内側のアロケータから受け取るブロック
├─ 余白（アライメントのための詰め物）
├─ Header（magic, size, prefix, id, source_location, prev, next）
├─ 前のガード 16 バイト（0xFD）
├─ 利用者のメモリ（size バイト） ← 返すポインタ
└─ 後ろのガード 16 バイト（0xFD）
```

利用者のメモリのアライメントを保つため、利用者のメモリの前に置く部分（`prefix`）の大きさを、アライメントの倍数に切り上げています。ヘッダは常に「利用者のメモリの 16 + `sizeof(Header)` バイト手前」にあるので、`Deallocate` に渡されたポインタからヘッダを一意に求められます。`prefix` はヘッダに覚えておき、内側のアロケータに返すときに、ブロックの先頭へ戻すのに使います。

ガードの値 `0xFD` は、MSVC のデバッグ版 CRT と同じ値です。デバッガのメモリウィンドウで `FD FD FD FD` が見えたら「ブロックの境界だ」と分かるように、慣れた値を使います。

### 検査のタイミング

`Deallocate` のたびに、前後のガードが `0xFD` のままか確かめます。壊れていれば、**どのファイルの何行目で確保したブロックか**を標準エラー出力に書き出してから、アサートに失敗します。

```text
ガードバイトが壊れています：C:\...\Tests\DebugAllocatorTests.cpp(84) で確保した 32 バイトのブロック（1 番目の確保）
```

ガードバイトの弱点は、**検出が解放のときまで遅れる**ことです。壊した瞬間には分かりません。そこで、生きているすべてのブロックのガードを確かめる `CheckAllGuards` も用意しました。たとえば、フレームの終わりに毎回呼べば、「このフレームの間に誰かが壊した」というところまで範囲を絞れます。ブロックの数に比例する時間がかかるので、怪しいときだけ有効にします。

> **実務の話**　ガードバイトは、**飛び越える書き込み**は検出できません。`array[size + 100] = x` のように、ガードの外側に直接書き込むと、ガードは壊れず、隣のブロックが壊れます。ガードの大きさを増やせば検出できる範囲は広がりますが、限りがあります。確実に止めたいときは、26.4節のガードページを使います。

## 26.2 埋め尽くしパターン（未初期化・解放済みメモリの可視化）

埋め尽くしは、[第4章](chapter04.md)で `DebugFill` として作り、各アロケータで使ってきました。

| 値 | 意味 | 見えたときに疑うこと |
|---|---|---|
| `0xCD` | 確保した直後で、まだ誰も書いていない | 初期化を忘れたメンバ |
| `0xDD` | 解放済み | 解放した後のアクセス（ダングリングポインタ） |
| `0xFD` | ガードバイト | 範囲外への書き込み |

ポインタが `0xDDDDDDDDDDDDDDDD` になっていてアクセス違反で止まったなら、「解放したオブジェクトのメンバのポインタをたどった」と、ほぼ断定できます。浮動小数点数が `-4.31602e+08`（`0xCDCDCDCD`）なら、初期化を忘れています。

`DebugAllocator` は、`GMEM_ENABLE_DEBUG_FILL` の設定にかかわらず、**常に**埋め尽くします。`DebugAllocator` を使うと決めた時点で、遅くなるのは承知のうえだからです。

`FreedMemoryIsFilled` のテストのとおり、解放したブロックは `0xDD` で埋まります。ただし、内側のアロケータが解放したブロックの中に管理情報（空きリストのつなぎなど）を書くと、その部分は上書きされます。

## 26.3 リーク検出：確保元の記録（`std::source_location` / `std::stacktrace`）

### `std::source_location` を既定の引数で受け取る

`Allocate` の3番目の引数に注目してください。

```cpp
[[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment,
                             std::source_location location = std::source_location::current()) noexcept
```

`std::source_location::current()` を**既定の引数**に書くと、その値は**呼び出した側**の場所になります。既定の引数は、呼び出した場所で評価されるからです。呼び出す側は何も書かなくても、`heap.Allocate(100)` と書いた行のファイル名と行番号が自動的に入ります。C++17 までは `__FILE__` と `__LINE__` を渡すマクロで包む必要がありましたが、C++20 からはマクロがいりません。

記録はヘッダに置きます。`std::source_location` の中身は、ファイル名と関数名の文字列へのポインタと、行と列の番号だけです。文字列そのものは実行ファイルの読み取り専用のデータにあるので、コピーのコストはほとんどありません。

### 生きているブロックのリスト

生きているブロックは、ヘッダの `prev` と `next` で双方向リストにつないでいます。追加の確保なしで、全部をたどれます。`ReportLeaks` は、残っているブロックを次の形で書き出します。

```text
C:\...\Tests\DebugAllocatorTests.cpp(125): リーク：20 バイト（2 番目の確保）
```

`ファイル名(行):` の形は、Visual Studio の出力ウィンドウでダブルクリックすると、その行に飛べる形式です。`OutputDebugString` で出力ウィンドウに出せば、リークの一覧からそのままソースへ飛べます。

**何番目の確保か**（`id`）も記録しています。同じ行で何度も確保している場合、どの回がリークしたかを区別するためです。テストを決まった手順で実行すれば `id` も毎回同じになるので、「`id` が 2 の確保で止める」という条件付きのブレークポイントを置けます。MSVC のデバッグ版 CRT の `_CrtSetBreakAlloc` と同じ考え方です。

### `std::stacktrace` との比較

`std::source_location` が分かるのは、`Allocate` を呼んだ1か所だけです。しかし実際には、`Allocate` を直接呼ぶのは `New` やコンテナなどの共通のコードで、知りたいのはその呼び出し元です。そういうときは、C++23 の `std::stacktrace` で、コールスタック全体を記録できます。

```cpp
auto trace = std::stacktrace::current(); // 確保のとき：リターンアドレスを集めるだけ
// ...
std::puts(std::to_string(trace).c_str()); // 報告のとき：関数名とファイル名を解決する
```

コストを測りました（Release、本章のベンチマーク）。

| 処理 | 時間 |
|---|---|
| `std::source_location::current()` | 0.8 ns |
| `std::stacktrace::current()` | 6.9 µs |
| `std::to_string(stacktrace)`（名前の解決） | 50 µs |

`std::stacktrace::current()` は、1回で約 7µs かかります。本書の TLSF の確保（13ns）の 500 倍です。すべての確保で記録すれば、ゲームは動かなくなります。さらに、`std::stacktrace` は既定でグローバルな `new` を使って、記録を保存します。

実務では、次のように使い分けます。

- 普段は `std::source_location` だけを記録する（ほぼ無料）
- リークが見つかり、その行が共通のコードだと分かったら、**その大きさ、またはその `id` の確保だけ**スタックトレースを記録するように、条件を付けて有効にする
- 名前の解決（文字列への変換）は、報告するときにだけ行う。`std::stacktrace_entry` はアドレスだけを持っているので、記録は軽い

> **実務の話**　多くのエンジンでは、確保のたびにスタックトレースを記録する機能を、別のツール（メモリプロファイラ）に任せています。ゲームの中ではアドレスの配列だけを記録してソケットで外へ送り、名前の解決は PC 側のツールで行います。次章のメモリトラッキングでは、この方向に進みます。

### 二重解放の検出

`Deallocate` では、ヘッダの `magic` を確かめます。確保のときに `kLiveMagic` を書き、解放のときに `kFreedMagic` に書き換えます。

- `kFreedMagic` なら、二重解放
- どちらでもなければ、このアロケータが確保したメモリではない（またはヘッダが壊れている）

どちらの場合も、内側のアロケータには渡さずに戻ります。二重解放をそのまま内側のアロケータに渡すと、空きリストが壊れ、何フレームも後に、まったく関係のない場所でクラッシュするからです。

この検出には限界があります。解放したブロックは内側のアロケータに返るので、内側のアロケータが、その場所に空きリストのつなぎを書いたり、別の確保で使い回したりすると、`magic` は消えます。テストの `DetectsDoubleFree` では、個別の解放で何もしないリニアアロケータを内側に使って確かめています。確実に検出したいときは、次の節のガードページを使います。

## 26.4 解放済み領域へのアクセス検出（デコミット・`VirtualProtect`）

ガードバイトも埋め尽くしも、バグを「後で」見つける仕組みです。**壊した瞬間に**止めるには、CPU の仕組みを借ります。[第5章](chapter05.md)で見たとおり、コミットしていないページにアクセスすると、CPU が例外を起こし、プログラムはその場で止まります。デバッガは、壊した命令そのものを指します。

Windows には、この考え方をすべての `malloc` に適用する「ページヒープ」という機能があります（`gflags /p /enable game.exe /full`）。本書のアロケータは `malloc` を使わないので、同じものを自分で作ります。

**`Allocators/include/gmem/GuardedPageAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/VirtualMemory.h"

#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// GuardedPageAllocator（ページヒープ）
//   確保ごとに専用のページを使い、範囲外へのアクセスと、解放した後のアクセスを、その場でクラッシュさせる
//   デバッグ用のアロケータ。Windows の「ページヒープ」と同じ考え方。
//   - ブロックを専用のページの末尾に置き、直後のページはコミットしない（ガードページ）
//     → ブロックの末尾を越えて書き込むと、その場でアクセス違反になる
//   - 解放したら、そのページのコミットを解除する
//     → 解放した後に読み書きすると、その場でアクセス違反になる（二重解放も、ヘッダを読んだ時点で止まる）
//   - 解放したページのアドレスは使い回さない（予約したアドレス空間を先頭から順に使う）
//   1回の確保で最低 3 ページ（12KB）のアドレス空間と、2 ページ分の物理メモリを使うので、とても遅く、メモリも多く使う。
//   バグを探すときに、疑わしいサブシステムのアロケータだけを差し替えて使う。
//
//   [ヘッダのページ][データのページ ... |ブロック][ガードページ]
//------------------------------------------------------------------------------

class GuardedPageAllocator
{
public:
    // reserveSize バイトのアドレス空間を予約する（大きめに予約しておく。例：数十 GB）
    explicit GuardedPageAllocator(std::size_t reserveSize) noexcept;

    GuardedPageAllocator(const GuardedPageAllocator&) = delete;
    GuardedPageAllocator& operator=(const GuardedPageAllocator&) = delete;

    // alignment はページサイズ以下。ブロックの末尾は、alignment の切り上げの分だけガードページの手前になる
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_memory.Contains(ptr);
    }

    [[nodiscard]] std::size_t LiveCount() const noexcept
    {
        return m_liveCount;
    }

    // 使ったアドレス空間（使い回さないので、増え続ける）
    [[nodiscard]] std::size_t UsedAddressSpace() const noexcept
    {
        return m_next;
    }

private:
    struct Header
    {
        std::uint64_t magic;
        std::size_t size;
        std::size_t dataPages;
    };

    VirtualMemory m_memory;
    std::size_t m_pageSize = 0;
    std::size_t m_next = 0; // 次に使うアドレス（予約の先頭からのバイト数）
    std::size_t m_liveCount = 0;
};

} // namespace gmem
```


**`Allocators/src/GuardedPageAllocator.cpp`**（新規）

```cpp
#include "gmem/GuardedPageAllocator.h"

#include <new>

namespace gmem {

namespace {

constexpr std::uint64_t kMagic = 0x6A4A'8DED'BA6E'5EEDull;

} // namespace

GuardedPageAllocator::GuardedPageAllocator(std::size_t reserveSize) noexcept : m_pageSize(GetPageSize())
{
    auto memory = VirtualMemory::Reserve(reserveSize);
    GMEM_ASSERT(memory.has_value(), "アドレス空間を予約できませんでした");
    if (memory)
    {
        m_memory = std::move(*memory);
    }
}

void* GuardedPageAllocator::Allocate(std::size_t size, std::size_t alignment) noexcept
{
    GMEM_ASSERT(IsPowerOfTwo(alignment) && alignment <= m_pageSize, "alignment はページサイズ以下の 2 のべき乗であること");
    if (size == 0 || size > m_memory.Size())
    {
        return nullptr;
    }

    // ヘッダのページ + データのページ + ガードページ
    const std::size_t blockBytes = AlignUp(size, alignment);
    const std::size_t dataPages = AlignUp(blockBytes, m_pageSize) / m_pageSize;
    const std::size_t totalBytes = (1 + dataPages + 1) * m_pageSize;
    if (totalBytes > m_memory.Size() - m_next)
    {
        return nullptr; // 予約したアドレス空間を使い切った
    }

    const std::size_t headerOffset = m_next;
    if (!m_memory.Commit(headerOffset, (1 + dataPages) * m_pageSize)) // ガードページはコミットしない
    {
        return nullptr;
    }
    m_next += totalBytes;

    std::byte* headerPage = m_memory.Base() + headerOffset;
    ::new (headerPage) Header{kMagic, size, dataPages};

    // ブロックを、データのページの末尾（ガードページの直前）に置く
    std::byte* dataEnd = headerPage + (1 + dataPages) * m_pageSize;
    std::byte* block = dataEnd - blockBytes;
    ++m_liveCount;
    return block;
}

void GuardedPageAllocator::Deallocate(void* ptr) noexcept
{
    if (ptr == nullptr)
    {
        return;
    }
    GMEM_ASSERT(Owns(ptr), "このアロケータが確保したメモリではありません");

    // ブロックはデータの最初のページの中にあるので、その1つ前のページがヘッダのページ
    std::byte* firstDataPage = m_memory.Base() + AlignDown(static_cast<std::size_t>(static_cast<std::byte*>(ptr) - m_memory.Base()), m_pageSize);
    std::byte* headerPage = firstDataPage - m_pageSize;
    // 二重解放なら、ヘッダのページはコミットが解除されているので、ここでアクセス違反になる
    const Header* header = std::launder(reinterpret_cast<const Header*>(headerPage));
    GMEM_ASSERT(header->magic == kMagic, "このアロケータのブロックではありません");

    // ヘッダとデータのページのコミットを解除する。以後、このブロックに触るとアクセス違反になる。
    // アドレスは使い回さないので、解放した後のアクセスは必ず検出できる
    m_memory.Decommit(static_cast<std::size_t>(headerPage - m_memory.Base()), (1 + header->dataPages) * m_pageSize);
    --m_liveCount;
}

} // namespace gmem
```


### 配置：ブロックをガードページにぴったり付ける

1回の確保ごとに、次のページを使います。

```text
[ヘッダのページ][データのページ … ｜ブロック][ガードページ（コミットしない）]
```

ブロックを、データのページの**末尾**に置くのがポイントです。ブロックの最後のバイトのすぐ次が、コミットしていないガードページになります。1バイトでもはみ出して読み書きすると、その場でアクセス違反になります。

ただし、`alignment` の分だけ末尾に余りが出ます。たとえば 100 バイトを 16 バイトのアライメントで確保すると、ブロックは 112 バイト分の位置に置かれ、末尾の 12 バイトのはみ出しは検出できません。テストの `PlacesBlockAtEndOfPage` のように、`alignment` に 1 を渡せば、末尾がガードページにぴったり付きます。そのかわり、返すアドレスは整列しません。Windows のページヒープにも同じ問題があり、「末尾をそろえるか、アライメントを守るか」を選ぶようになっています。

手前にはみ出す書き込み（アンダーラン）は、ヘッダのページに当たるので、止まりません。アンダーランを調べたいときは、ブロックをデータのページの**先頭**に置き、ガードページを手前に置く逆の配置にします。

### 解放：デコミットし、アドレスを使い回さない

`Deallocate` は、ヘッダとデータのページのコミットを解除します。以後、そのブロックにアクセスすると、その場でアクセス違反になります。二重解放も、2回目の `Deallocate` がヘッダを読もうとした瞬間に止まります。

もう1つ大事なのは、**解放したアドレスを使い回さない**ことです。同じアドレスを次の確保で使うと、解放した後のアクセスが「新しいブロックへのアクセス」に見えてしまい、検出できなくなります。`GuardedPageAllocator` は、予約したアドレス空間を先頭から順に使うだけです。

x64 のユーザーモードのアドレス空間は 128TB あります。数十 GB を予約しても問題ありません。予約しただけのアドレス空間は、物理メモリを使いません（ページテーブルのためのわずかなメモリは使います）。

### `VirtualProtect` との違い

コミットを解除するかわりに、`VirtualProtect` でページを `PAGE_NOACCESS` にする方法もあります。物理メモリは残りますが、中身を見られなくなるだけで、デバッガからは中身を調べられます（デバッガは保護を一時的に外して読めます）。「解放されたオブジェクトに何が入っていたか」を調べたいときは、`VirtualProtect` が便利です。そのかわり、物理メモリが減りません。本書ではメモリを返せるデコミットを選びました。

### コスト

1回の確保と解放に **4.8µs** かかりました（Release、本章のベンチマーク）。TLSF の 13ns の約 370 倍です。毎回 `VirtualAlloc` と `VirtualFree` を呼び、カーネルに入り、ページテーブルを書き換え、TLB を無効にするからです。さらに、64 バイトの確保に 8KB の物理メモリを使います。

ゲーム全体をこのアロケータで動かすことはできません。**怪しいサブシステムのアロケータだけを差し替える**のが使い方です。本書のアロケータは、どれも同じ `Allocate` / `Deallocate` の形をしているので、差し替えは型を1つ変えるだけです。

> **実務の話**　「パーティクルを出すと、たまに落ちる」というバグを追うときは、パーティクルのプールを `GuardedPageAllocator` に差し替えたビルドを QA に渡します。数時間のテストプレイで、壊した瞬間のクラッシュダンプが届きます。遅くなるのはパーティクルの確保だけなので、ゲームは十分に遊べる速度で動きます。

## 26.5 AddressSanitizer への手動ポイズニング（`ASAN_POISON_MEMORY_REGION`）

ASan は、プログラムのすべてのメモリについて「アクセスしてよいか」を記録した影のメモリ（シャドウメモリ）を持ち、コンパイラが、すべての読み書きの前に影のメモリを確かめるコードを入れます。8 バイトにつき 1 バイトの影を使います。

ASan は `malloc` で確保したブロックの影を管理しますが、本書のアロケータの中で、どのブロックが使われていないかは知りません。そこで、ASan が公開している関数で、**アロケータ自身が**影を書き換えます。

- `ASAN_POISON_MEMORY_REGION(ptr, size)`：その範囲を「毒入り」にする。アクセスすると `use-after-poison` として報告される
- `ASAN_UNPOISON_MEMORY_REGION(ptr, size)`：毒を抜いて、アクセスできるようにする

**`Allocators/include/gmem/AsanSupport.h`**（新規）

```cpp
#pragma once

// AddressSanitizer への手動のポイズニング。
// AddressSanitizer は、malloc / new で確保したメモリは監視するが、本書のアロケータが VirtualAlloc で
// 確保した領域の中の、どのブロックが使われていないかは知らない。アロケータ自身が、
//   ・解放した範囲を「毒入り」（poison）にする → そこへのアクセスはエラーとして報告される
//   ・確保した範囲の毒を抜く（unpoison）
// ことで、アロケータの中の解放済みのメモリへのアクセスも検出できるようになる。
// /fsanitize=address でビルドしたときだけ有効になり、それ以外では何もしない。

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#define GMEM_ASAN_ENABLED 1
#define GMEM_ASAN_POISON(ptr, size) ASAN_POISON_MEMORY_REGION((ptr), (size))
#define GMEM_ASAN_UNPOISON(ptr, size) ASAN_UNPOISON_MEMORY_REGION((ptr), (size))
#else
#define GMEM_ASAN_ENABLED 0
#define GMEM_ASAN_POISON(ptr, size) ((void)(ptr), (void)(size))
#define GMEM_ASAN_UNPOISON(ptr, size) ((void)(ptr), (void)(size))
#endif
```


MSVC は、`/fsanitize=address` でビルドすると `__SANITIZE_ADDRESS__` を定義します。そのときだけ `<sanitizer/asan_interface.h>` を読み込み、それ以外では何もしないマクロにします。

### リニアアロケータに毒を入れる

**`Allocators/include/gmem/LinearAllocator.h`**（変更）

```diff
@@ -1,9 +1,10 @@
 #pragma once
 
 #include "gmem/Alignment.h"
+#include "gmem/AsanSupport.h"
 #include "gmem/DebugFill.h"
 
 #include <cstddef>
 
 namespace gmem {
 
@@ -35,12 +36,18 @@ public:
 
     LinearAllocator(LinearAllocator&& other) noexcept;
     LinearAllocator& operator=(LinearAllocator&& other) noexcept;
     LinearAllocator(const LinearAllocator&) = delete;
     LinearAllocator& operator=(const LinearAllocator&) = delete;
 
+    // AddressSanitizer の毒を残したまま壊すと、そのメモリを後で使う別のコード（スタックなど）で誤検出になる
+    ~LinearAllocator()
+    {
+        GMEM_ASAN_UNPOISON(m_begin, m_peak);
+    }
+
     [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
     {
         GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
 
         // 足し算があふれないように、引き算で残りと比べる
         const std::size_t padding = AlignmentPadding(m_begin + m_offset, alignment);
@@ -62,12 +69,13 @@ public:
         std::byte* ptr = m_begin + m_offset + padding;
         m_offset = newOffset;
         if (m_offset > m_peak)
         {
             m_peak = m_offset;
         }
+        GMEM_ASAN_UNPOISON(ptr, size); // 前に巻き戻した範囲なら毒が入っているので、確保した範囲だけ抜く
         DebugFill(ptr, size, kAllocatedFill);
         return ptr;
     }
 
     // 個別の解放はできないので何もしない。他のアロケータのポインタを渡すとアサートに失敗する
     void Deallocate([[maybe_unused]] void* ptr) noexcept
@@ -92,13 +100,16 @@ public:
     }
 
     // marker を取得した後に確保したメモリを、まとめて解放する
     void RewindTo(Marker marker) noexcept
     {
         GMEM_ASSERT(marker <= m_offset, "マーカーが現在の位置より先にあります");
+        // 詰め物の部分には前の巻き戻しの毒が残っていることがあるので、一度抜いてから埋める
+        GMEM_ASAN_UNPOISON(m_begin + marker, m_offset - marker);
         DebugFill(m_begin + marker, m_offset - marker, kFreedFill);
+        GMEM_ASAN_POISON(m_begin + marker, m_offset - marker); // 解放した範囲へのアクセスを検出する
         m_offset = marker;
     }
 
     // 領域を管理している場合、使っていない部分のコミットを解除して物理メモリを返す
     void TrimCommitted() noexcept;
 
```


**`Allocators/src/LinearAllocator.cpp`**（変更）

```diff
@@ -28,12 +28,13 @@ LinearAllocator::LinearAllocator(LinearAllocator&& other) noexcept
 }
 
 LinearAllocator& LinearAllocator::operator=(LinearAllocator&& other) noexcept
 {
     if (this != &other)
     {
+        GMEM_ASAN_UNPOISON(m_begin, m_peak); // 手放すメモリの毒を抜いておく
         m_begin = std::exchange(other.m_begin, nullptr);
         m_capacity = std::exchange(other.m_capacity, 0);
         m_offset = std::exchange(other.m_offset, 0);
         m_committed = std::exchange(other.m_committed, 0);
         m_peak = std::exchange(other.m_peak, 0);
         m_region = std::exchange(other.m_region, nullptr);
```


`RewindTo`（と、それを呼ぶ `Reset`）で、巻き戻した範囲に毒を入れ、`Allocate` で、確保した範囲の毒を抜きます。これで、`Reset` の後に、前のフレームのデータを読むバグを、ASan がその場で報告します。

3つ、気をつける点がありました。

1. **毒を抜いてから埋める**。`RewindTo` で `DebugFill` を呼ぶ範囲には、アライメントの詰め物の部分が含まれます。詰め物の部分は確保していないので、前の巻き戻しの毒が残っていることがあります。そのまま `memset` すると、アロケータ自身のアクセスが報告されます
2. **壊すときに毒を抜く**。リニアアロケータに渡すバッファは、スタック上の配列や `std::vector` のこともあります。毒を残したままアロケータが壊れると、その後で同じメモリを使う別のコードで誤検出が起きます。デストラクタと、ムーブ代入で前の領域を手放すときに、使った範囲（`m_peak` まで）の毒を抜きます
3. 毒を入れるのは、`m_offset` までの使った範囲だけ。まだ一度も使っていない範囲には入れない（入れても困らないが、コミットしていないページの影のメモリを書くことになり、無駄が多い）

### プールアロケータに毒を入れる

**`Allocators/include/gmem/PoolAllocator.h`**（変更）

```diff
@@ -1,9 +1,10 @@
 #pragma once
 
 #include "gmem/Alignment.h"
+#include "gmem/AsanSupport.h"
 #include "gmem/DebugFill.h"
 
 #include <algorithm>
 #include <cstddef>
 #include <cstring>
 
@@ -44,12 +45,17 @@ public:
 
     PoolAllocator(PoolAllocator&& other) noexcept;
     PoolAllocator& operator=(PoolAllocator&& other) noexcept;
     PoolAllocator(const PoolAllocator&) = delete;
     PoolAllocator& operator=(const PoolAllocator&) = delete;
 
+    ~PoolAllocator()
+    {
+        GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset); // 毒を残したまま壊さない
+    }
+
     // Allocator concept のための確保。size と alignment がブロックに収まらなければアサートに失敗し、nullptr を返す
     [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
     {
         if (size > m_blockSize || alignment > m_blockAlignment) [[unlikely]]
         {
             GMEM_ASSERT(false, "ブロックより大きい、またはアライメントが大きい確保です");
@@ -61,26 +67,28 @@ public:
     // ブロックを1つ確保する。空きがなければ nullptr
     [[nodiscard]] void* AllocateBlock() noexcept
     {
         void* block = nullptr;
         if (m_freeList != nullptr)
         {
-            // 1. 解放されたブロックがあれば、それを使う
+            // 1. 解放されたブロックがあれば、それを使う（つなぎを読む前に、毒を抜く）
             block = m_freeList;
+            GMEM_ASAN_UNPOISON(block, m_blockSize);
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
+            GMEM_ASAN_UNPOISON(block, m_blockSize); // Reset の後なら毒が入っている
         }
         else [[unlikely]]
         {
             return nullptr; // 空きがない
         }
 
@@ -98,12 +106,13 @@ public:
         }
         GMEM_ASSERT(IsBlockPointer(ptr), "このプールのブロックの先頭ではありません");
         GMEM_ASSERT(m_usedBlocks > 0, "解放の回数が確保の回数より多くなっています");
 
         DebugFill(ptr, m_blockSize, kFreedFill);
         WriteNext(ptr, m_freeList); // 空きブロックの中に「次の空きブロック」を書き込む
+        GMEM_ASAN_POISON(ptr, m_blockSize); // 解放したブロックへのアクセスを検出する
         m_freeList = ptr;
         --m_usedBlocks;
     }
 
     // ptr が、このプールのブロックの範囲にあれば true（使用中かどうかは問わない）
     [[nodiscard]] bool Owns(const void* ptr) const noexcept
```


**`Allocators/src/PoolAllocator.cpp`**（変更）

```diff
@@ -48,12 +48,13 @@ PoolAllocator::PoolAllocator(PoolAllocator&& other) noexcept
 }
 
 PoolAllocator& PoolAllocator::operator=(PoolAllocator&& other) noexcept
 {
     if (this != &other)
     {
+        GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset);
         m_begin = std::exchange(other.m_begin, nullptr);
         m_capacity = std::exchange(other.m_capacity, 0);
         m_blockSize = std::exchange(other.m_blockSize, 0);
         m_blockAlignment = std::exchange(other.m_blockAlignment, 0);
         m_freeList = std::exchange(other.m_freeList, nullptr);
         m_untouchedOffset = std::exchange(other.m_untouchedOffset, 0);
@@ -75,13 +76,15 @@ bool PoolAllocator::CommitUpTo(std::size_t offset) noexcept
     m_committed = std::min(m_region->CommittedSize(), m_capacity);
     return true;
 }
 
 void PoolAllocator::Reset() noexcept
 {
+    GMEM_ASAN_UNPOISON(m_begin, m_untouchedOffset); // 解放済みのブロックの毒を抜いてから埋める
     DebugFill(m_begin, m_untouchedOffset, kFreedFill);
+    GMEM_ASAN_POISON(m_begin, m_untouchedOffset);
     m_freeList = nullptr;
     m_untouchedOffset = 0;
     m_usedBlocks = 0;
 }
 
 } // namespace gmem
```


プールでは、ブロックを返すときに、空きリストのつなぎを書いてから、ブロック全体に毒を入れます。確保のときは、空きリストからつなぎを読む**前に**毒を抜きます。順番を間違えると、アロケータ自身が毒入りのメモリを読むことになり、報告されます。

### テストが ASan に捕まる

ASan を有効にしてテストを実行すると、さっそく報告が出ました。

```text
==2232==ERROR: AddressSanitizer: use-after-poison on address 0x12002732fd40
READ of size 1 at 0x12002732fd40 thread T0
    #2 0x7ff7d0b23a84 in FrameAllocatorTest_RecycledFrameIsFilledInDebug_Test::TestBody(void) C:\...\Tests\FrameAllocatorTests.cpp:181
```

これまでの章のテストには、「解放したメモリが `0xDD` で埋まっていること」を確かめるものがありました。テストは意図して、解放済みのメモリを読んでいます。ASan は正しく仕事をしています。

テストのほうを直します。解放済みのメモリを読むための道具 `PeekFreed` を `TestUtil.h` に足し、読む 1 バイトだけ毒を抜いて読みます。

**`Tests/TestUtil.h`**（変更）

```diff
@@ -1,10 +1,11 @@
 #pragma once
 
 // テストで共通して使う道具
 
+#include "gmem/AsanSupport.h"
 #include "gmem/Assert.h"
 
 #include <cstddef>
 #include <cstdint>
 
 namespace gmem::test {
@@ -39,12 +40,28 @@ inline void FillPattern(void* ptr, std::size_t size, std::uint32_t seed) noexcep
             return false;
         }
     }
     return true;
 }
 
+//------------------------------------------------------------------------------
+// PeekFreed
+//   解放済みのメモリ（埋め尽くしの値）を、テストで確かめるために読む。
+//   AddressSanitizer を有効にしたビルドでは、アロケータが解放済みのメモリに毒を入れているので、
+//   読む 1 バイトだけ毒を抜いて読み、元に戻す。
+//------------------------------------------------------------------------------
+
+[[nodiscard]] inline std::byte PeekFreed(const std::byte* ptr, std::size_t index) noexcept
+{
+    const std::byte* p = ptr + index;
+    GMEM_ASAN_UNPOISON(p, 1);
+    const std::byte value = *p;
+    GMEM_ASAN_POISON(p, 1);
+    return value;
+}
+
 //------------------------------------------------------------------------------
 // ScopedAssertCatcher
 //   生きている間だけアサートのハンドラを差し替え、失敗の回数を数える。
 //   アサートに失敗しても処理は続行する（AssertAction::Continue）。
 //   ハンドラは関数ポインタなので、同時に使えるのは1つだけ。
 //------------------------------------------------------------------------------
```


**`Tests/DoubleEndedStackAllocatorTests.cpp`**（変更）

```diff
@@ -228,14 +228,14 @@ TEST_F(DoubleEndedStackTest, DebugFillOnUpperDeallocate)
 #if !GMEM_ENABLE_DEBUG_FILL
     GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
 #else
     auto* p = static_cast<std::byte*>(m_allocator.Allocate(StackEnd::Upper, 32));
     EXPECT_EQ(p[0], gmem::kAllocatedFill);
     m_allocator.Deallocate(StackEnd::Upper, p);
-    EXPECT_EQ(p[0], gmem::kFreedFill);
-    EXPECT_EQ(p[31], gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 31), gmem::kFreedFill);
 #endif
 }
 
 TEST_F(DoubleEndedStackTest, ViewWorksThroughIAllocator)
 {
     View upper = m_allocator.GetView(StackEnd::Upper);
```


**`Tests/FrameAllocatorTests.cpp`**（変更）

```diff
@@ -175,13 +175,13 @@ TEST_F(FrameAllocatorTest, RecycledFrameIsFilledInDebug)
 #else
     gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);
     auto* p = static_cast<std::byte*>(allocator.Allocate(16));
     allocator.BeginFrame();
     EXPECT_EQ(p[0], gmem::kAllocatedFill); // 1フレームはそのまま
     allocator.BeginFrame();
-    EXPECT_EQ(p[0], gmem::kFreedFill); // 使い回すときに埋められる
+    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill); // 使い回すときに埋められる
 #endif
 }
 
 TEST_F(FrameAllocatorTest, DeallocateOfExpiredDataAsserts)
 {
     GMEM_SKIP_IF_ASSERTS_DISABLED();
```


**`Tests/LinearAllocatorTests.cpp`**（変更）

```diff
@@ -202,14 +202,14 @@ TEST_F(LinearAllocatorTest, DebugFillMarksAllocatedAndFreedMemory)
 #else
     auto* p = static_cast<std::byte*>(m_allocator.Allocate(16));
     EXPECT_EQ(p[0], gmem::kAllocatedFill);
     EXPECT_EQ(p[15], gmem::kAllocatedFill);
 
     m_allocator.Reset();
-    EXPECT_EQ(p[0], gmem::kFreedFill);
-    EXPECT_EQ(p[15], gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 15), gmem::kFreedFill);
 #endif
 }
 
 TEST_F(LinearAllocatorTest, DeallocateForeignPointerAsserts)
 {
     GMEM_SKIP_IF_ASSERTS_DISABLED();
```


**`Tests/PoolAllocatorTests.cpp`**（変更）

```diff
@@ -185,13 +185,13 @@ TEST_F(PoolAllocatorTest, DebugFillDoesNotBreakFreeList)
 #if !GMEM_ENABLE_DEBUG_FILL
     GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
 #else
     auto* a = static_cast<std::byte*>(m_pool.AllocateBlock());
     EXPECT_EQ(a[0], gmem::kAllocatedFill);
     m_pool.Deallocate(a);
-    EXPECT_EQ(a[8], gmem::kFreedFill);  // つなぎのポインタ（先頭 8 バイト）より後ろは 0xDD
+    EXPECT_EQ(gmem::test::PeekFreed(a, 8), gmem::kFreedFill);  // つなぎのポインタ（先頭 8 バイト）より後ろは 0xDD
     EXPECT_EQ(m_pool.AllocateBlock(), a); // つなぎは壊れていない
 #endif
 }
 
 TEST(PoolAllocatorRegionTest, OnDemandRegionIsCommittedLazily)
 {
```


**`Tests/StackAllocatorTests.cpp`**（変更）

```diff
@@ -203,14 +203,14 @@ TEST_F(StackAllocatorTest, DebugFillOnDeallocate)
 {
 #if !GMEM_ENABLE_DEBUG_FILL
     GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
 #else
     auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
     m_allocator.Deallocate(p);
-    EXPECT_EQ(p[0], gmem::kFreedFill);
-    EXPECT_EQ(p[31], gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill);
+    EXPECT_EQ(gmem::test::PeekFreed(p, 31), gmem::kFreedFill);
 #endif
 }
 
 TEST_F(StackAllocatorTest, MoveTransfersState)
 {
     void* a = m_allocator.Allocate(64);
```


修正した後、ASan を有効にしたビルドで、すべてのテストが報告なしで通りました。

> **実務の話**　ASan を有効にしたビルドは、2〜3 倍遅く、メモリを多く使います。それでも、多くのスタジオが、毎晩の自動テストを ASan のビルドで回しています。手動のポイズニングを入れておくと、自前のアロケータを使っている部分も、その網にかかるようになります。

## 26.6 ビルド構成によるデバッグ機能の切り替え（ゼロコスト化）

デバッグ機能は、リリースのビルドでは跡形もなく消えなければなりません。本書では、3つの方法を使い分けています。

| 方法 | 例 | 無効なときに残るもの |
|---|---|---|
| マクロ | `GMEM_ASSERT`、`GMEM_ASAN_POISON` | 何も残らない |
| `#if` で中身を消す関数 | `DebugFill` | 空の関数（インライン展開で消える） |
| 型の差し替え | `MaybeDebugAllocator<A>` | 何も残らない（ラッパの層ごと消える） |

`DebugAllocator` を切り替えるスイッチを `Config.h` に足します。

**`Allocators/include/gmem/Config.h`**（変更）

```diff
@@ -51,12 +51,17 @@
 
 // デバッグ用の埋め尽くし：確保したメモリと解放したメモリを決まった値で埋める。Debug だけで有効
 #if !defined(GMEM_ENABLE_DEBUG_FILL)
 #define GMEM_ENABLE_DEBUG_FILL GMEM_CONFIG_DEBUG
 #endif
 
+// デバッグ用のアロケータ（第26章の MaybeDebugAllocator）：Debug だけで有効
+#if !defined(GMEM_ENABLE_DEBUG_ALLOCATOR)
+#define GMEM_ENABLE_DEBUG_ALLOCATOR GMEM_CONFIG_DEBUG
+#endif
+
 //------------------------------------------------------------------------------
 // コンパイラ固有の機能
 //------------------------------------------------------------------------------
 
 #define GMEM_FORCEINLINE __forceinline
 #define GMEM_NOINLINE __declspec(noinline)
```


`DebugAllocator.h` の末尾にある `MaybeDebugAllocator<A>` は、スイッチが有効なら `DebugAllocator<A>`、無効なら `A` そのものになる型の別名です。

```cpp
// 例：サブシステムのヒープ
gmem::MaybeDebugAllocator<gmem::TlsfAllocator> m_heap{*region};
```

Debug のビルドではガードバイトとリークの検出が付き、Profile と Release では素の TLSF になります。`DebugAllocator` のコンストラクタは引数をそのまま内側のアロケータに転送するので、同じ書き方で構築できます。ラッパを「中身が空になる関数」で作るのではなく、型ごと差し替えるので、ヘッダの分の余分なメモリも使いません。

切り替えのスイッチの一覧です。どれもコンパイラのオプション（`/D`）で上書きできます。

| スイッチ | Debug | Profile | Release | 内容 |
|---|---|---|---|---|
| `GMEM_ENABLE_ASSERTS` | 1 | 1 | 0 | アサート |
| `GMEM_ENABLE_DEBUG_FILL` | 1 | 0 | 0 | 埋め尽くし |
| `GMEM_ENABLE_DEBUG_ALLOCATOR` | 1 | 0 | 0 | `MaybeDebugAllocator` |
| `GMEM_ASAN_ENABLED` | `-p:GmemAsan=true` のときだけ 1 | ← | ← | ASan への手動のポイズニング |

`GuardedPageAllocator` は、スイッチで自動的には切り替えません。とても遅いので、調べたいときに、調べたいアロケータの型だけを手で書き換えて使います。

## 26.7 テスト

**`Tests/DebugAllocatorTests.cpp`**（新規）

```cpp
// 第26章 デバッグ支援機能のテスト

#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/AsanSupport.h"
#include "gmem/DebugAllocator.h"
#include "gmem/GuardedPageAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>

using namespace gmem::literals;

namespace gmem::test {

//------------------------------------------------------------------------------
// DebugAllocator も、ほかのアロケータと同じ共通テストを通る
//------------------------------------------------------------------------------

struct DebugTlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 256;
    static constexpr std::size_t kCapacity = 1_MiB;

    DebugTlsfEnv() : buffer(kCapacity), allocator(buffer.data(), buffer.size()) {}

    DebugAllocator<TlsfAllocator>& Get()
    {
        return allocator;
    }

    std::vector<std::byte> buffer;
    DebugAllocator<TlsfAllocator> allocator;
};

using DebugAllocatorTypes = ::testing::Types<DebugTlsfEnv>;
INSTANTIATE_TYPED_TEST_SUITE_P(Debug, AllocatorConformanceTest, DebugAllocatorTypes);

} // namespace gmem::test

namespace {

using gmem::DebugAllocator;
using gmem::test::ScopedAssertCatcher;

class DebugAllocatorTest : public ::testing::Test
{
protected:
    std::vector<std::byte> m_buffer = std::vector<std::byte>(1_MiB);
    DebugAllocator<gmem::TlsfAllocator> m_allocator{m_buffer.data(), m_buffer.size()};
};

TEST_F(DebugAllocatorTest, ReturnsAlignedMemoryWithGuards)
{
    for (std::size_t alignment : {8u, 16u, 64u, 256u, 4096u})
    {
        void* p = m_allocator.Allocate(100, alignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(gmem::IsAligned(p, alignment));
        // 前後のガードは 0xFD
        auto* bytes = static_cast<std::byte*>(p);
        EXPECT_EQ(bytes[-1], DebugAllocator<gmem::TlsfAllocator>::kGuardFill);
        EXPECT_EQ(bytes[100], DebugAllocator<gmem::TlsfAllocator>::kGuardFill);
        // 確保した直後は 0xCD で埋まっている（構成によらない）
        EXPECT_EQ(bytes[0], gmem::kAllocatedFill);
        m_allocator.Deallocate(p);
    }
    EXPECT_EQ(m_allocator.LiveCount(), 0u);
    EXPECT_EQ(m_allocator.ErrorCount(), 0u);
}

TEST_F(DebugAllocatorTest, DetectsBufferOverrun)
{
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    p[32] = std::byte{0}; // 1 バイトはみ出して書き込む
    EXPECT_EQ(m_allocator.CheckAllGuards(), 1u);

    ScopedAssertCatcher catcher;
    m_allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.ErrorCount(), 1u);
#if GMEM_ENABLE_ASSERTS
    EXPECT_EQ(catcher.Count(), 1);
#endif
}

TEST_F(DebugAllocatorTest, DetectsBufferUnderrun)
{
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(32));
    p[-3] = std::byte{0}; // 手前にはみ出して書き込む
    ScopedAssertCatcher catcher;
    m_allocator.Deallocate(p);
    EXPECT_EQ(m_allocator.ErrorCount(), 1u);
}

TEST(DebugAllocatorDoubleFreeTest, DetectsDoubleFree)
{
    // 内側のアロケータが解放したメモリを書き換えると印が消えるので、
    // 個別の解放で何もしないリニアアロケータで確かめる
    std::vector<std::byte> buffer(64_KiB);
    DebugAllocator<gmem::LinearAllocator> allocator(buffer.data(), buffer.size());
    void* p = allocator.Allocate(64);
    allocator.Deallocate(p);
    EXPECT_EQ(allocator.ErrorCount(), 0u);

    ScopedAssertCatcher catcher;
    allocator.Deallocate(p);
    EXPECT_EQ(allocator.ErrorCount(), 1u);
    EXPECT_EQ(allocator.LiveCount(), 0u); // 二重解放でリストが壊れていない
}

TEST_F(DebugAllocatorTest, ReportsLeaksWithSourceLocation)
{
    void* a = m_allocator.Allocate(10);
    const unsigned leakLine = __LINE__ + 1;
    void* leaked = m_allocator.Allocate(20);
    void* b = m_allocator.Allocate(30);
    m_allocator.Deallocate(a);
    m_allocator.Deallocate(b);

    // 生きているブロックは leaked だけ
    std::vector<gmem::DebugAllocationInfo> live;
    m_allocator.ForEachLive([&](const gmem::DebugAllocationInfo& info) { live.push_back(info); });
    ASSERT_EQ(live.size(), 1u);
    EXPECT_EQ(live[0].ptr, leaked);
    EXPECT_EQ(live[0].size, 20u);
    EXPECT_EQ(live[0].id, 2u);
    EXPECT_EQ(live[0].location.line(), leakLine);
    EXPECT_NE(std::string(live[0].location.file_name()).find("DebugAllocatorTests.cpp"), std::string::npos);

    // 報告の文字列に「ファイル名(行)」が含まれる（Visual Studio の出力ウィンドウでダブルクリックして飛べる形）
    std::FILE* file = nullptr;
    ASSERT_EQ(tmpfile_s(&file), 0);
    EXPECT_EQ(m_allocator.ReportLeaks(file), 1u);
    std::rewind(file);
    char text[512]{};
    const std::size_t length = std::fread(text, 1, sizeof(text) - 1, file);
    std::fclose(file);
    EXPECT_NE(std::string(text, length).find("DebugAllocatorTests.cpp(" + std::to_string(leakLine) + ")"),
              std::string::npos);

    m_allocator.Deallocate(leaked);
    EXPECT_EQ(m_allocator.LiveCount(), 0u);
}

TEST_F(DebugAllocatorTest, FreedMemoryIsFilled)
{
    // 解放したブロックは 0xDD で埋められる（内側のアロケータが管理情報を書く部分を除く）
    auto* p = static_cast<std::byte*>(m_allocator.Allocate(256));
    gmem::test::FillPattern(p, 256, 1);
    m_allocator.Deallocate(p);
    EXPECT_EQ(p[128], gmem::kFreedFill);
}

TEST(MaybeDebugAllocatorTest, SelectedByBuildConfiguration)
{
    using Heap = gmem::MaybeDebugAllocator<gmem::TlsfAllocator>;
#if GMEM_ENABLE_DEBUG_ALLOCATOR
    static_assert(std::is_same_v<Heap, DebugAllocator<gmem::TlsfAllocator>>);
#else
    static_assert(std::is_same_v<Heap, gmem::TlsfAllocator>);
#endif
    // どちらの構成でも、同じ書き方で構築して使える
    std::vector<std::byte> buffer(64_KiB);
    Heap heap(buffer.data(), buffer.size());
    void* p = heap.Allocate(100);
    ASSERT_NE(p, nullptr);
    heap.Deallocate(p);
}

//------------------------------------------------------------------------------
// GuardedPageAllocator
//------------------------------------------------------------------------------

TEST(GuardedPageAllocatorTest, PlacesBlockAtEndOfPage)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    const std::size_t page = gmem::GetPageSize();
    for (std::size_t size : {1u, 16u, 100u, 4096u, 10000u})
    {
        auto* p = static_cast<std::byte*>(allocator.Allocate(size, 1));
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(allocator.Owns(p));
        // ブロックの末尾がページ境界（＝ガードページの先頭）にぴったり合う
        EXPECT_TRUE(gmem::IsAligned(p + size, page));
        gmem::test::FillPattern(p, size, 7);
        EXPECT_TRUE(gmem::test::CheckPattern(p, size, 7));
        allocator.Deallocate(p);
    }
    EXPECT_EQ(allocator.LiveCount(), 0u);
}

TEST(GuardedPageAllocatorTest, NeverReusesAddresses)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    void* a = allocator.Allocate(64);
    allocator.Deallocate(a);
    void* b = allocator.Allocate(64);
    EXPECT_NE(a, b);
    allocator.Deallocate(b);
    EXPECT_EQ(allocator.UsedAddressSpace(), 2 * 3 * gmem::GetPageSize());
}

TEST(GuardedPageAllocatorTest, ReturnsNullWhenAddressSpaceRunsOut)
{
    gmem::GuardedPageAllocator allocator(64_KiB); // 16 ページ：3 ページずつなら 5 回まで
    int count = 0;
    while (void* p = allocator.Allocate(64))
    {
        allocator.Deallocate(p);
        ++count;
    }
    EXPECT_EQ(count, 5);
}

// 以下はアサートではなく、OS のアクセス違反で止まる。すべての構成で確かめられる

TEST(GuardedPageAllocatorDeathTest, OverrunCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    p[63] = std::byte{1}; // 範囲内は問題ない
    EXPECT_DEATH(p[64] = std::byte{1}, "");
}

TEST(GuardedPageAllocatorDeathTest, UseAfterFreeCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    allocator.Deallocate(const_cast<std::byte*>(p));
    EXPECT_DEATH(static_cast<void>(p[0]), "");
}

TEST(GuardedPageAllocatorDeathTest, DoubleFreeCrashesImmediately)
{
    gmem::GuardedPageAllocator allocator(64_MiB);
    void* p = allocator.Allocate(64);
    allocator.Deallocate(p);
    EXPECT_DEATH(allocator.Deallocate(p), "");
}

//------------------------------------------------------------------------------
// AddressSanitizer との連携（ASan を有効にしたビルドでだけ確かめる）
//------------------------------------------------------------------------------

#if GMEM_ASAN_ENABLED

TEST(AsanDeathTest, LinearAllocatorPoisonsAfterReset)
{
    std::vector<std::byte> buffer(4_KiB);
    gmem::LinearAllocator allocator(buffer.data(), buffer.size());
    auto* p = static_cast<volatile std::byte*>(allocator.Allocate(64));
    p[0] = std::byte{1};
    allocator.Reset();
    EXPECT_DEATH(static_cast<void>(p[0]), "use-after-poison");
}

TEST(AsanDeathTest, PoolAllocatorPoisonsFreedBlock)
{
    std::vector<std::byte> buffer(4_KiB);
    gmem::PoolAllocator pool(buffer.data(), buffer.size(), 64);
    auto* p = static_cast<volatile std::byte*>(pool.AllocateBlock());
    pool.Deallocate(const_cast<std::byte*>(p));
    EXPECT_DEATH(static_cast<void>(p[32]), "use-after-poison");
}

#endif

} // namespace
```


- `DebugAllocator<TlsfAllocator>` も、[第7章](chapter07.md)の共通のテストを通ります。ガードとヘッダの分だけ使える容量は減りますが、アロケータとしての約束は変わりません
- `GuardedPageAllocatorDeathTest` の3つのテストは、アサートではなく OS のアクセス違反で止まることを確かめます。Release のビルドでも確かめられます
- `AsanDeathTest` は、ASan を有効にしたビルドだけでコンパイルされます。報告の文字列に `use-after-poison` が含まれることを確かめます

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -34,20 +34,23 @@
     <Import Project="..\Build\Common.props" />
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
+    <ClInclude Include="include\gmem\AsanSupport.h" />
     <ClInclude Include="include\gmem\AtomicLinearAllocator.h" />
     <ClInclude Include="include\gmem\BuddyAllocator.h" />
     <ClInclude Include="include\gmem\Config.h" />
+    <ClInclude Include="include\gmem\DebugAllocator.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\GlobalNewHook.h" />
+    <ClInclude Include="include\gmem\GuardedPageAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\JobSystem.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\Lock.h" />
     <ClInclude Include="include\gmem\LockFreePool.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
@@ -78,12 +81,13 @@
     <ClCompile Include="src\AtomicLinearAllocator.cpp" />
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\GlobalNewHook.cpp" />
+    <ClCompile Include="src\GuardedPageAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
     <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\PerWorkerAllocators.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -42,12 +42,13 @@
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="AtomicLinearAllocatorTests.cpp" />
     <ClCompile Include="BuddyAllocatorTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
+    <ClCompile Include="DebugAllocatorTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
     <ClCompile Include="JobAllocatorTests.cpp" />
     <ClCompile Include="Learning\ConcurrencyTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
```


ASan を有効にしたビルドは、次のように作って実行します。ASan の実行時ライブラリ（DLL）が見つかるように、ツールセットの `bin` を `PATH` に足します。

```powershell
msbuild Allocators.slnx -p:Configuration=Debug -p:Platform=x64 -p:GmemAsan=true -t:Rebuild
$env:PATH = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64;" + $env:PATH
.\Out\bin\x64\Debug\Tests.exe --gtest_brief=1
```

| 構成 | 実行したテスト | 結果 |
|---|---|---|
| Debug | 443 | 430 成功、13 スキップ |
| Debug（ASan） | 445 | 432 成功、13 スキップ（`AsanDeathTest` の 2 個を含む） |
| Profile | 443 | 425 成功、18 スキップ |
| Release | 443 | 393 成功、50 スキップ |

## 26.8 ベンチマーク

**`Benchmarks/DebugAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/DebugAllocator.h"
#include "gmem/GuardedPageAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <source_location>
#include <stacktrace>

using namespace gmem::literals;

namespace {

// TLSF を DebugAllocator で包んだもの。第13章の TlsfEnv と同じ条件の領域を使う
struct DebugTlsfEnv
{
    DebugTlsfEnv()
        : region([this] {
              (void)arena.Initialize({.reserveSize = 128_MiB});
              return *arena.CreateRegion({.name = "DebugTlsf", .size = 64_MiB, .prefault = true});
          }()),
          allocator(*region)
    {
    }

    gmem::DebugAllocator<gmem::TlsfAllocator>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::DebugAllocator<gmem::TlsfAllocator> allocator;
};

// 1回の確保と解放：GuardedPageAllocator（VirtualAlloc と VirtualFree が毎回走る）
void BM_GuardedPage_AllocDealloc(benchmark::State& state)
{
    // アドレスを使い回さないので、繰り返しの回数ぶんのアドレス空間を予約しておく
    gmem::GuardedPageAllocator allocator(64_GiB);
    const auto size = static_cast<std::size_t>(state.range(0));
    for (auto _ : state)
    {
        void* p = allocator.Allocate(size);
        benchmark::DoNotOptimize(p);
        allocator.Deallocate(p);
    }
    state.SetItemsProcessed(state.iterations());
}

// 確保した場所を記録するコスト：std::source_location（コンパイル時に決まる値をコピーするだけ）
void BM_Capture_SourceLocation(benchmark::State& state)
{
    for (auto _ : state)
    {
        auto location = std::source_location::current();
        benchmark::DoNotOptimize(location);
    }
}

// 確保した場所を記録するコスト：std::stacktrace（スタックをたどってリターンアドレスを集める）
void BM_Capture_Stacktrace(benchmark::State& state)
{
    for (auto _ : state)
    {
        auto trace = std::stacktrace::current();
        benchmark::DoNotOptimize(trace);
    }
}

// 記録したスタックトレースを、関数名とファイル名の文字列にするコスト（リークを報告するときだけ払う）
void BM_Stacktrace_ToString(benchmark::State& state)
{
    const auto trace = std::stacktrace::current();
    for (auto _ : state)
    {
        auto text = std::to_string(trace);
        benchmark::DoNotOptimize(text);
    }
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(DebugTlsfEnv);
BENCHMARK(BM_GuardedPage_AllocDealloc)->Arg(64)->Arg(4096)->Iterations(200'000);
BENCHMARK(BM_Capture_SourceLocation);
BENCHMARK(BM_Capture_Stacktrace);
BENCHMARK(BM_Stacktrace_ToString)->Unit(benchmark::kMicrosecond);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -41,12 +41,13 @@
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="AtomicLinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
+    <ClCompile Include="DebugAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="JobAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
```


```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="DebugTlsf|GuardedPage|<TlsfEnv>" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

`DebugAllocator<TlsfAllocator>` と、素の `TlsfAllocator` の比較です（Release、3回の平均）。

| ベンチマーク | TLSF | Debug + TLSF | 倍率 |
|---|---|---|---|
| 確保と解放（16 B） | 12.9 ns | 25.4 ns | 2.0 |
| 確保と解放（256 B） | 13.6 ns | 27.6 ns | 2.0 |
| 確保と解放（4 KB） | 13.5 ns | 53.7 ns | 4.0 |
| 1000 個 LIFO | 12.9 µs | 26.7 µs | 2.1 |
| ゲームを模した確保の列 | 1,587 µs | 4,124 µs | 2.6 |
| `GuardedPageAllocator`（64 B） | ― | 4,823 ns | 約 370 |

`DebugAllocator` のコストは、およそ 2〜3 倍です。大きなブロックほど倍率が上がるのは、確保のたびに利用者のメモリ全体を `0xCD` で、解放のたびに `0xDD` で埋めるからです。4KB の確保では、8KB 分の `memset` が加わります。デバッグのビルドで常に有効にしておいても、遊べる速さを保てる範囲です。

一方、`GuardedPageAllocator` は 1回 4.8µs で、桁が違います。1フレームに 1000 回確保するサブシステムに使うと、それだけで 5ms かかります。用途を絞って使う道具です。

## まとめ

- 自前のアロケータの中は、デバッグ版 CRT にも ASan にも見えない。バグを見つける仕組みは、アロケータ自身が持つ必要がある
- `DebugAllocator<A>` は、どんなアロケータにもガードバイト、埋め尽くし、確保した場所の記録、リークと二重解放の検出を足す。コストはおよそ 2〜3 倍
- `std::source_location` を既定の引数にすると、マクロなしで呼び出した場所を記録できる。`std::stacktrace` は 1 回 7µs かかるので、条件を付けて使う
- `GuardedPageAllocator` は、ガードページとデコミットで、範囲外のアクセスと解放した後のアクセスを、その場で止める。1 回 4.8µs と非常に遅いので、怪しいサブシステムにだけ使う
- ASan への手動のポイズニングで、リニアアロケータとプールの解放済みのメモリへのアクセスを、ASan が報告するようにした。毒を残したまま壊さないこと
- デバッグの機能は、マクロと型の差し替えで、リリースのビルドから完全に消す
