# 第4章　基本の型とエラー処理

## この章で作るもの

第1章の`read`は、ファイルが見つからないと`"(not found)"`という文字列を返しました。前章の`hako-bench`は、失敗すると例外を投げて終わります。どちらも、これから作るライブラリには使えません。

この章では、ライブラリ全体で使う2つの約束を決めます。

- 失敗を、戻り値で確実に伝える（`error.hpp`）
- バイト列を、位置と長さを間違えにくい形で受け渡す（`bytes.hpp`）

最後に、この2つを使ってホストOSのファイルを読む関数を作り、テストします。

## 問題：失敗の伝え方が決まっていない

読み込みに失敗したことを伝える方法は、いくつもあります。ありがちなものを並べてみます。

| 方法 | 困ること |
|---|---|
| 特別な値を返す（`"(not found)"`、`-1`） | 本物のデータと区別できない |
| `bool`を返す | なぜ失敗したのか分からない |
| `std::optional`を返す | 同じく、理由が分からない |
| 例外を投げる | 関数の宣言を見ても、失敗することが分からない |

例外は、失敗がめったに起きない場面ではよくできた仕組みです。しかし、ファイルシステムでは「見つからない」が日常的に起こります。パッチ、DLC、本体の順に探せば、多くの検索は最初の2か所で失敗します。

では、失敗したときの費用はどれくらい違うのでしょうか。何もせず、すぐ成功か失敗を返すだけの関数で比べました。`expected`は、これから使う`std::expected`です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe error-cost
```

| | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| 例外、成功 | 1.8 ns | 0.8 ns |
| `expected`、成功 | 1.2 ns | 1.2 ns |
| 例外、失敗 | 1,596 ns | 808 ns |
| `expected`、失敗 | 1.0 ns | 1.2 ns |

環境は前章と同じで、2万回をまとめて測って割った値の、15回の中央値です。

成功したときは、どちらも1ナノ秒前後で、差を気にする必要はありません。失敗したときは、例外が約700〜1,600倍かかりました。

ただし、この数字だけで決めてはいけません。前章で、存在しないファイルを開こうとするとWindowsで約12マイクロ秒かかりました。それに比べれば、例外の約1.6マイクロ秒は1割ほどです。例外の費用が目立つのは、第18章で検索がメモリ上の表を引くだけになり、ナノ秒の世界に入ってからです。

本書が例外を使わない主な理由は、速さよりも、**失敗する可能性が関数の宣言に現れること**です。

## 考え方1：成功か失敗のどちらかを持つ型

C++23の`std::expected<T, E>`は、「成功したときの値`T`」か「失敗の理由`E`」の、どちらか一方を持つ型です。

```mermaid
flowchart LR
    F["host_file_size(path)"] --> R{"Result&lt;uint64_t&gt;"}
    R -->|成功| V["値：10"]
    R -->|失敗| E["Error::not_found"]
```

使い方は`std::optional`に似ています。`if (result)`で成功を確かめ、`*result`で値を、`result.error()`で理由を取り出します。

失敗の理由には何を入れるべきでしょうか。候補は、文字列、OSのエラー番号、自前の`enum`です。

本書は`enum`を選びます。基準は「呼び出した側が、理由によって行動を変えられるか」です。`not_found`なら次の層を探し、`io`なら利用者に知らせる、という分岐は`enum`なら簡単に書けます。文字列では比較が面倒で、メモリの確保も起こります。OSのエラー番号は環境によって値が違うので、移植できません。

失うものもあります。「どのファイルで失敗したか」は`enum`に入りません。それは呼び出した側が知っていることなので、記録も呼び出した側で行います。どの深さで失敗したかまで追いたい大規模なシステムでは、詳しい情報を持つ構造体のほうが勝ちます。

## 考え方2：バイト列を1つの値として渡す

Cの流儀では、バッファを「先頭へのポインター」と「長さ」の2つに分けて渡します。この2つは、いつでも食い違えます。

`std::span<std::byte>`は、両方を1つにまとめた型です。データは持たず、よそにある連続した領域を指すだけなので、コピーしても軽く済みます。`subspan`で一部を切り出せば、位置と長さが一緒に動きます。

要素の型に`char`ではなく`std::byte`を使うのは、文字でも数値でもない「ただのバイト」だと示すためです。`std::byte`どうしは足し算ができないので、うっかり計算に使うとコンパイルエラーになります。

### 構造体をそのままバイト列と見なせる条件

本書では、目次のような表を「バイト列を読んだら、そのまま構造体の配列になる」形にします。これができる型には条件があります。次の2つの構造体を比べてください。

```text
struct Packed {              struct HasPadding {
    uint32_t id;                 uint32_t id;
    uint32_t flags;              // ここに4バイトのすき間
    uint64_t offset;             uint64_t offset;
};                           };
```

どちらも16バイトです。ところが右側には、コンパイラが`offset`を8の倍数の位置に置くために入れた、**パディング（padding）**と呼ばれるすき間があります。すき間の中身は決まっていないので、同じ値の構造体を書き出しても、毎回違うバイト列になるおそれがあります。すると、ハッシュ値も変わってしまいます。

この条件を、C++20のコンセプトで表します。

`code/ch04/include/hako/bytes.hpp`：

```cpp
#pragma once
// バイト列と、そのままディスクに置ける型の扱い。
#include "hako/config.hpp"

#include <cstddef>
#include <span>
#include <type_traits>
#include <vector>

namespace hako {

using ByteSpan = std::span<const std::byte>;
using MutableByteSpan = std::span<std::byte>;

// バイト列として読み書きしてよい型。
// 2つ目の条件は、値が決まらない詰め物（パディング）を持つ型を除く
template <class T>
concept Pod = std::is_trivially_copyable_v<T> && std::has_unique_object_representations_v<T>;

template <Pod T>
ByteSpan bytes_of(const T& value) {
    return std::as_bytes(std::span(&value, 1));
}

template <Pod T>
MutableByteSpan writable_bytes_of(T& value) {
    return std::as_writable_bytes(std::span(&value, 1));
}

template <Pod T>
MutableByteSpan writable_bytes_of(std::vector<T>& values) {
    return std::as_writable_bytes(std::span(values));
}

} // namespace hako
```

`std::has_unique_object_representations_v`は、「値が同じなら、バイト列も必ず同じ」という型だけで真になります。すき間のある型は、ここで弾かれます。

`writable_bytes_of`は、確保済みの配列を、書き込めるバイト列として見せる関数です。ディスクから読んだバイトを、ここへ直接書き込みます。逆向きの操作、つまり手元のバイト列を`reinterpret_cast`で構造体と見なす書き方は、使いません。その場所に構造体のオブジェクトが存在することや、アドレスが正しい倍数になっていることが保証されないからです。

## 実装

`code/ch04`は、前章の完成状態に次のファイルを加えたものです。`CMakeLists.txt`には、追加した`.cpp`の名前を書き足しています。

| 追加したファイル | 内容 |
|---|---|
| `include/hako/error.hpp`、`src/error.cpp` | エラーの型 |
| `include/hako/bytes.hpp` | 上で見たバイト列の型 |
| `include/hako/host_file.hpp`、`src/host_file.cpp` | ホストのファイルを読む関数 |
| `tests/error_test.cpp`、`bytes_test.cpp`、`host_file_test.cpp` | テスト |
| `bench/error_cost.*`、`bench/micro.hpp` | 上の表を作った測定 |

### 段階1：エラーの型

`code/ch04/include/hako/error.hpp`：

```cpp
#pragma once
// 失敗の表し方。公開APIは例外を投げず、Result<T>を返す。
#include "hako/config.hpp"

#include <cstdint>
#include <expected>
#include <string_view>

namespace hako {

enum class Error : std::uint8_t {
    not_found,        // その名前のものがない
    io,               // OSが読み書きに失敗した
    end_of_file,      // 求めた長さに届かず終わった
    invalid_argument, // 呼び出し方が誤っている
};

std::string_view to_string(Error error);

template <class T>
using Result = std::expected<T, Error>;

using Status = Result<void>;

[[nodiscard]] constexpr std::unexpected<Error> fail(Error error) {
    return std::unexpected(error);
}

} // namespace hako

// 失敗なら、そのまま呼び出し元へ返す。値は使わない
#define HAKO_TRY(expression)                                                                       \
    do {                                                                                           \
        if (const auto& hako_result = (expression); !hako_result)                                  \
            return ::hako::fail(hako_result.error());                                              \
    } while (false)
```

`Result<T>`は`std::expected<T, Error>`の短い名前です。値を返さず、成否だけを伝える関数には`Status`を使います。

`HAKO_TRY`は「失敗したら、その理由を持ってすぐ帰る」を1行で書くためのマクロです。これがないと、呼び出しのたびに同じ`if`文を書くことになり、読むべき処理が埋もれます。関数では実現できません。呼び出し元の`return`を、関数の中から行うことはできないからです。

マクロの中で`const auto&`と参照で受けているのは、結果をコピーしないためです。`auto`で受けると、変数を渡したときに、大きな配列の入った結果が丸ごとコピーされます。

エラーの種類は、この章で必要な4つだけにしました。使う場面が来てから増やします。

`code/ch04/src/error.cpp`：

```cpp
#include "hako/error.hpp"

#include <utility>

namespace hako {

std::string_view to_string(Error error) {
    switch (error) {
    case Error::not_found:
        return "not found";
    case Error::io:
        return "I/O error";
    case Error::end_of_file:
        return "unexpected end of file";
    case Error::invalid_argument:
        return "invalid argument";
    }
    std::unreachable();
}

} // namespace hako
```

`switch`に`default`を書いていないのは、わざとです。種類を増やして文章を書き忘れると、GCCとClangが警告で教えてくれます。`std::unreachable()`はC++23の関数で、「ここには来ない」とコンパイラに伝えます。本当に来てしまうと未定義動作になるので、全部の場合を書いたと言い切れる場所にだけ置きます。

### 段階2：ホストのファイルを読む

`code/ch04/include/hako/host_file.hpp`：

```cpp
#pragma once
// ホストOSのファイルを読む最小の関数。std::filesystem::pathを使ってよいのは、こうした境界だけ。
#include "hako/bytes.hpp"
#include "hako/error.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace hako {

Result<std::uint64_t> host_file_size(const std::filesystem::path& path);

// offsetからoutの長さちょうどを読む。足りなければend_of_file。
// メモリは確保しない（ifstreamの内部を除く）。[任意] 複数のスレッドから同時に呼べる
Status read_host_file(const std::filesystem::path& path, std::uint64_t offset, MutableByteSpan out);

// 全体を読む。バッファはこの関数が確保する。ツールとテスト用
Result<std::vector<std::byte>> read_whole_host_file(const std::filesystem::path& path);

} // namespace hako
```

読み込み先の用意を、誰が受け持つかに注目してください。`read_host_file`は、呼び出した側が渡した場所に書き込むだけで、メモリを確保しません。毎フレーム呼ばれる処理では、確保の回数を呼び出し側で管理できることが重要です。便利さを優先した`read_whole_host_file`は自分で確保するので、用途を「ツールとテスト」に限っています。

`code/ch04/src/host_file.cpp`：

```cpp
#include "hako/host_file.hpp"

#include <fstream>
#include <limits>
#include <system_error>

namespace hako {

Result<std::uint64_t> host_file_size(const std::filesystem::path& path) {
    std::error_code ec; // 渡さないと例外で知らせる版になる
    const auto status = std::filesystem::status(path, ec);
    if (status.type() == std::filesystem::file_type::not_found) {
        return fail(Error::not_found);
    }
    if (ec) {
        return fail(Error::io);
    }
    if (!std::filesystem::is_regular_file(status)) {
        return fail(Error::invalid_argument);
    }
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        return fail(Error::io);
    }
    return size;
}

Status read_host_file(const std::filesystem::path& path, std::uint64_t offset,
                      MutableByteSpan out) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        return fail(Error::invalid_argument);
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        // 開けなかった理由は標準C++では分からないので、失敗してから調べる
        const auto size = host_file_size(path);
        return fail(size ? Error::io : size.error());
    }
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (file.eof()) {
        return fail(Error::end_of_file);
    }
    if (!file) {
        return fail(Error::io);
    }
    return {};
}

Result<std::vector<std::byte>> read_whole_host_file(const std::filesystem::path& path) {
    return host_file_size(path).and_then([&](std::uint64_t size) -> Result<std::vector<std::byte>> {
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        HAKO_TRY(read_host_file(path, 0, bytes));
        return bytes;
    });
}

} // namespace hako
```

3つの点を説明します。

**1. `std::error_code`を渡す。** `std::filesystem`の関数の多くには、例外を投げる版と、`std::error_code`に書き込む版があります。本書は後者を使います。

**2. 開けなかった理由は、後から調べる。** `std::ifstream`は、開けなかったことしか教えてくれません。そこで、失敗したときだけ`host_file_size`を呼んで理由を調べます。先に存在を確かめてから開く順番にしないのは、2つの理由からです。うまくいく場合にも余計な1回が増えます。さらに、確かめてから開くまでの間に、ほかのプログラムがファイルを消すこともあります。

**3. `and_then`でつなぐ。** `expected`の`and_then`は、成功していれば次の処理に値を渡し、失敗していれば理由をそのまま返します。「サイズを調べ、成功したら読む」が、`if`なしで書けます。

## テスト

境界の値を重点的に確かめます。10バイトのファイルなら、9バイト目は読め、10バイト目からは読めません。

`code/ch04/tests/host_file_test.cpp`（抜粋）：

```cpp
HAKO_TEST("host file: the end of the file is the last valid position") {
    const TempDir dir("boundary");
    const auto path = dir.write("a.bin", "0123456789");
    std::array<std::byte, 1> one{};
    CHECK(hako::read_host_file(path, 9, one));
    CHECK(hako::read_host_file(path, 10, one).error() == Error::end_of_file);
    CHECK(hako::read_host_file(path, 1000, one).error() == Error::end_of_file);
    CHECK(hako::read_host_file(path, ~0ull, one).error() == Error::invalid_argument);
    CHECK(hako::read_host_file(path, 10, {}));
}
```

最後の行は、末尾から0バイト読む場合です。これは成功とします。「残り全部を読む」処理で残りが0になることは普通にあり、そのたびに特別扱いをさせたくないからです。

途中までしか読めなかった場合は、失敗にします。

`code/ch04/tests/host_file_test.cpp`（抜粋）：

```cpp
HAKO_TEST("host file: a short read is an error, not a partial success") {
    const TempDir dir("short");
    const auto path = dir.write("a.bin", "0123456789");
    std::array<std::byte, 11> out{};
    CHECK(hako::read_host_file(path, 0, out).error() == Error::end_of_file);
}
```

読めたバイト数を返して呼び出し側に任せる設計もあります。しかし、確かめ忘れると、半分だけ正しいデータが静かに使われてしまいます。求めた長さが読めるはずだと分かっている場面では、失敗と決めたほうが安全です。

構造体がどんなバイト列になるかも確かめます。

`code/ch04/tests/bytes_test.cpp`（抜粋）：

```cpp
HAKO_TEST("a struct is written as little-endian bytes") {
    const Packed value{1, 0x0A0B0C0D, 0x1122334455667788};
    const hako::ByteSpan bytes = hako::bytes_of(value);
    REQUIRE(bytes.size() == 16);
    CHECK(bytes[0] == std::byte{1});
    CHECK(bytes[4] == std::byte{0x0D});
    CHECK(bytes[7] == std::byte{0x0A});
    CHECK(bytes[8] == std::byte{0x88});
}
```

`0x0A0B0C0D`の先頭のバイトが`0x0D`、つまり下の桁から並んでいます。これがリトルエンディアンです。

`code/ch04`で、第2章と同じ3つのコマンドを実行します。テストの一覧は次のようになります。

```powershell
.\out\msvc\tests\Release\hako-tests.exe
```

```text
[ ok ] a struct is written as little-endian bytes
[ ok ] bytes written into an array become its elements
[ ok ] HAKO_TRY returns the error to the caller
[ ok ] every error has its own text
[ ok ] host file: reads a range
[ ok ] host file: the end of the file is the last valid position
[ ok ] host file: a short read is an error, not a partial success
[ ok ] host file: missing files and directories are told apart
[ ok ] host file: reads whole files, including empty ones
[ ok ] version is reported
10 run, 0 failed
```

## 設計を振り返る

**`std::expected`の弱点は、無視できてしまうことです。** 戻り値を受け取らずに捨てても、コンパイラが必ず警告するとは限りません。

**メモリの確保に失敗したときは、例外が出ます。** `std::vector`は`std::bad_alloc`を投げます。本書はこれを`Result`に変換しません。ゲームでは、メモリが尽きた後に続けられる処理がほとんどないためです。その代わり、読み込みの経路では確保そのものをなくしていきます。

**`read_host_file`は呼ばれるたびにファイルを開きます。** 前章の測定によれば、これは遅い方式Aです。開いたまま使い回す仕組みは、第6章のハンドルと、第12章の`StdFileDevice`で作ります。

## 演習

1. **確認**：`tests/bytes_test.cpp`の`HasPadding`を`hako::bytes_of`に渡し、コンパイルエラーの内容を読んでください。どうすれば`Pod`の条件を満たす型になりますか。
2. **改造**：ファイルの指定した位置から、`Pod`な型の値を1個読む`read_host_object<T>(path, offset)`を作ってください。
3. **設計**：エラーに「失敗したファイルの名前」を含めたいという要望が来ました。`Error`をどう変えますか。変えずに応える方法はありますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::expected](https://en.cppreference.com/w/cpp/utility/expected)
- [cppreference：std::has_unique_object_representations](https://en.cppreference.com/w/cpp/types/has_unique_object_representations)
- [cppreference：std::span](https://en.cppreference.com/w/cpp/container/span)
