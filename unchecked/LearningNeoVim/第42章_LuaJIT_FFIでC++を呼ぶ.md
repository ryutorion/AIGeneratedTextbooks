# 第42章 LuaJIT FFIでC++を呼ぶ

> **この章のねらい**：textkit の `word_counter` を、C の関数として使える DLL にし、Neovim の Lua から LuaJIT の FFI で直接呼びます。C++ のライブラリを C の API で包むときの決まり（`extern "C"`、中身を見せない型、例外を外に出さない、メモリーの持ち主）と、Neovim の中で DLL を扱うときの注意を学びます。

第5部と第6部では、clang-format や CMake などの外部の道具を、`vim.system()` で別のプロセスとして動かしてきました（第30章）。この方法は安全ですが、呼ぶたびにプロセスを起動し、結果を文字列でやり取りします。

Neovim の Lua は LuaJIT で動いていて、LuaJIT には **FFI**（Foreign Function Interface）という機能があります（`:help lua-luajit`）。FFI を使うと、DLL の中の C の関数を、Lua から普通の関数のように呼べます。プロセスを起動せず、データも文字列にせずに渡せます。

この章では、第1部から育ててきた textkit を DLL にして、Neovim から呼びます。

## 42.1 C++ のコードを Neovim から使う方法

方法はいくつかあります。

| 方法 | しくみ | 向いているとき | 章 |
|---|---|---|---|
| 別のプロセスとして動かす | `vim.system()` で起動し、出力を読む | すでにある道具を使う。時間がかかってもよい | 第30章 |
| LuaJIT の FFI | DLL の C の関数を、Lua から直接呼ぶ | 小さな処理を何度も呼ぶ。自分で DLL を作れる | この章 |
| Lua の C モジュール | `require()` で読み込める DLL を、Lua の C API で書く | Lua のテーブルなどを C の側で直接扱いたい | 42.9 |
| msgpack-RPC | C++ のプログラムが、Neovim に API を呼びに来る | C++ のプログラムが主で、Neovim を操作したい | 第43章 |

FFI の良いところは、C の側に Lua のことを何も書かなくてよいところです。C の関数を DLL から外に見せるだけで、Lua の側で宣言を書けば呼べます。そのぶん、宣言を間違えると、Neovim ごと落ちることがあります（42.7）。

## 42.2 C の API を作る

FFI で呼べるのは、C の関数です。C++ のクラスや `std::string` は、そのままでは渡せません。そこで、textkit に、`word_counter` を C の関数で包む API を加えます。

### なぜ C の関数なのか

C++ の関数の名前は、コンパイラーが引数の型などを付け加えた名前（マングルされた名前）で DLL に入ります。`textkit::word_counter::total()` は、MSVC では `?total@word_counter@textkit@@...` のような名前になり、付け加え方はコンパイラーごとに違います。クラスのメモリーの並びや、例外の投げ方も、コンパイラーごとに決まっています。

`extern "C"` を付けた関数は、名前がそのまま DLL に入り、呼び方も C の決まりに従います。C の決まりは、どのコンパイラーでも、LuaJIT でも同じなので、外から呼べます。

### ヘッダー

textkit に `include\textkit\textkit_c.h` を作ります。

```cpp
// textkit の C の API（第42章）
// C++ の型を使わずに、C の関数として word_counter を使えるようにする。
// LuaJIT の FFI など、C の関数しか呼べないところから使うためのもの。
#pragma once

#include <stddef.h>

// DLL から関数を外に見せる印。DLL を作るときは dllexport、使う側では dllimport にする
#if defined(_WIN32)
#    if defined(TEXTKIT_C_BUILD)
#        define TEXTKIT_C_API __declspec(dllexport)
#    else
#        define TEXTKIT_C_API __declspec(dllimport)
#    endif
#else
#    define TEXTKIT_C_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

// 単語を数えるもの。中身は見せない（使う側はポインターだけを持つ）
typedef struct textkit_counter textkit_counter;

// most_common の結果の 1 つ。word は NUL で終わらないので、len と一緒に使う
typedef struct textkit_entry {
    const char* word;
    size_t len;
    size_t count;
} textkit_entry;

// 新しく作る。作れなければ NULL。使い終わったら textkit_counter_free() で消す
TEXTKIT_C_API textkit_counter* textkit_counter_new(void);

// 消す。NULL を渡してもよい
TEXTKIT_C_API void textkit_counter_free(textkit_counter* counter);

// text の len バイトに含まれる単語を数えて加える。成功なら 0、失敗なら -1
TEXTKIT_C_API int textkit_counter_add(textkit_counter* counter, const char* text, size_t len);

// word の len バイトの単語の出現回数を返す
TEXTKIT_C_API size_t textkit_counter_count(const textkit_counter* counter, const char* word, size_t len);

// これまでに数えた単語の総数を返す
TEXTKIT_C_API size_t textkit_counter_total(const textkit_counter* counter);

// 出現回数の多い順に、最大 n 個を out に書き、書いた数を返す。out は n 個ぶんの大きさが要る。
// out の word が指す文字列は counter が持つ。次にこの関数を呼ぶか、counter を消すまで使える
TEXTKIT_C_API size_t textkit_counter_most_common(textkit_counter* counter, size_t n, textkit_entry* out);

#ifdef __cplusplus
} // extern "C"
#endif
```

- **`TEXTKIT_C_API`**：Windows の DLL では、外に見せる関数に `__declspec(dllexport)` を付けます。DLL を作るときは `TEXTKIT_C_BUILD` を定義して `dllexport` に、このヘッダーを使う側では `dllimport` になるようにしています。Windows 以外では、外に見せる印を付けます。
- **`extern "C"`**：C++ のコンパイラーで読んだときだけ、`extern "C" { … }` で囲みます。C のコンパイラーは `extern "C"` を知らないので、`#ifdef __cplusplus` で分けます。
- **`textkit_counter`**：中身を書かずに、名前だけを宣言した構造体です。使う側は、このポインターを受け取って、関数に渡すだけです。中身は C++ の側だけが知っています。C++ の pimpl と同じ考え方で、`word_counter` の中を変えても、使う側に影響しません。
- **文字列**：`const char*` と長さ（`size_t`）の組で渡します。`std::string_view` を C の型に分けたものです。NUL で終わることを前提にしないので、長さを数え直す手間がかかりません。
- **`textkit_entry`**：`most_common()` の結果の 1 つです。`std::pair<std::string, std::size_t>` を、C の構造体にしました。
- **型を `<stddef.h>` のものだけにする**：`size_t` は C にもあります。`<cstddef>` ではなく `<stddef.h>` を使うのは、C のコンパイラーでも読めるようにするためです。

### 持ち主を決める

C の API では、メモリーを誰が確保して、誰が解放するかを、コメントで決めておくしかありません。C++ のように、`std::unique_ptr` で表すことはできないからです。この API の決まりは、次のとおりです。

| もの | 確保する | 解放する |
|---|---|---|
| `textkit_counter` | DLL（`textkit_counter_new()`） | 使う側が `textkit_counter_free()` を呼ぶ |
| `textkit_counter_add()` などに渡す文字列 | 使う側 | 使う側。DLL は呼ばれている間だけ読み、覚えておかない |
| `textkit_entry` の配列 | 使う側（`n` 個ぶん） | 使う側 |
| `textkit_entry` の `word` が指す文字列 | DLL（counter の中） | DLL。次に `textkit_counter_most_common()` を呼ぶか、counter を消すまで使える |

確保した側が解放する、というのが大切です。DLL の中で `new` したものを、使う側の `free()` で解放してはいけません。DLL と使う側が、別々のメモリーの管理（ランタイム）を使っていることがあるからです。

### 実装

`src\textkit_c.cpp` を作ります。

```cpp
// textkit の C の API の実装（第42章）
#include "textkit/textkit_c.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "textkit/word_counter.h"

// C の側からは中身の見えない型。C++ の側では、word_counter と most_common の結果を持つ
struct textkit_counter {
    textkit::word_counter impl;
    // most_common の結果。textkit_entry の word は、この中の文字列を指す
    std::vector<std::pair<std::string, std::size_t>> common;
};

// C の関数から C++ の例外を外に出さない。呼んだ側（LuaJIT）は例外を受け止められない

textkit_counter* textkit_counter_new(void)
{
    try {
        return new textkit_counter{};
    } catch (...) {
        return nullptr;
    }
}

void textkit_counter_free(textkit_counter* counter)
{
    delete counter;
}

int textkit_counter_add(textkit_counter* counter, const char* text, size_t len)
{
    if (counter == nullptr || (text == nullptr && len != 0)) {
        return -1;
    }
    try {
        counter->impl.add(std::string_view(text, len));
        return 0;
    } catch (...) {
        return -1;
    }
}

size_t textkit_counter_count(const textkit_counter* counter, const char* word, size_t len)
{
    if (counter == nullptr || (word == nullptr && len != 0)) {
        return 0;
    }
    return counter->impl.count(std::string_view(word, len));
}

size_t textkit_counter_total(const textkit_counter* counter)
{
    if (counter == nullptr) {
        return 0;
    }
    return counter->impl.total();
}

size_t textkit_counter_most_common(textkit_counter* counter, size_t n, textkit_entry* out)
{
    if (counter == nullptr || out == nullptr) {
        return 0;
    }
    try {
        counter->common = counter->impl.most_common(n);
    } catch (...) {
        counter->common.clear();
        return 0;
    }
    for (std::size_t i = 0; i < counter->common.size(); ++i) {
        const auto& [word, count] = counter->common[i];
        out[i] = textkit_entry{word.data(), word.size(), count};
    }
    return counter->common.size();
}
```

- **`struct textkit_counter`**：ヘッダーで名前だけを宣言した構造体の中身です。`word_counter` と、`most_common()` の結果を持ちます。
- **関数の定義**：`textkit_c.h` で `extern "C"` を付けて宣言したので、定義のほうに付け直さなくても、C の名前になります。
- **`try` と `catch (...)`**：C の関数から、C++ の例外を外に出してはいけません。LuaJIT は C++ の例外を受け止められないので、Neovim が落ちます。`new` や `std::string` の確保は `std::bad_alloc` を投げることがあるので、すべて受け止めて、`nullptr` や `-1` で知らせます。
- **NULL の確かめ**：C の API は、使う側の誤りで `NULL` が渡されることを考えて、確かめます。`textkit_counter_free(NULL)` は、`free(NULL)` と同じく、何もしません。
- **`common`**：`most_common()` が返した `std::vector` を、counter の中に取っておき、`textkit_entry` の `word` にはその中の文字列を指させます。関数の中の一時的な `vector` を指させると、関数から戻ったときに消えてしまいます。

### CMake に加える

textkit の `CMakeLists.txt` の最後に、次を加えます。

```cmake
# Neovim から LuaJIT の FFI で呼ぶための DLL（第42章）
add_library(textkit_c SHARED src/textkit_c.cpp)
target_link_libraries(textkit_c PRIVATE textkit)
target_compile_definitions(textkit_c PRIVATE TEXTKIT_C_BUILD)
# Linux などで、静的ライブラリの textkit を共有ライブラリに入れられるようにする
set_target_properties(textkit PROPERTIES POSITION_INDEPENDENT_CODE ON)
```

- **`add_library(textkit_c SHARED …)`**：`SHARED` で、DLL を作ります。今までの `textkit` は、`SHARED` を付けていないので静的ライブラリ（`.lib`）です。
- **`target_link_libraries(textkit_c PRIVATE textkit)`**：DLL の中に、静的ライブラリの `textkit` を入れます。DLL を 1 つ置けば動くようにするためです。
- **`target_compile_definitions(… TEXTKIT_C_BUILD)`**：DLL を作るときだけ、`TEXTKIT_C_API` が `dllexport` になります。
- **`POSITION_INDEPENDENT_CODE`**：Linux などで、静的ライブラリを共有ライブラリに入れるときに要る設定です。Windows では何もしません。第38章のように Linux でもビルドするときのために書いておきます。

## 42.3 64 ビットの DLL をビルドする

### 32 ビットと 64 ビット

DLL は、読み込むプログラムと同じ種類（32 ビットか 64 ビットか）でなければ読み込めません。第2章で入れた Neovim は 64 ビットです。

ところが、スタートメニューから開く Developer PowerShell は、何も指定しないと 32 ビット（x86）向けのコンパイラーを使います（Microsoft の Developer PowerShell のドキュメントの表で、既定は x86 です）。今までの `textkit_demo.exe` は、32 ビットのプログラムとして作られていたかもしれません。プログラムとしては問題なく動きますが、DLL は 64 ビットで作る必要があります。

`cl` を引数なしで実行すると、最初の行に、どちら向けのコンパイラーかが出ます。

```powershell
cl
```

最後が `for x86` なら 32 ビット、`for x64` なら 64 ビットです。

### 64 ビットの Developer PowerShell を開く

普通の PowerShell（Windows Terminal）を開き、次を実行します。

```powershell
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
```

- **`vswhere.exe`**：Visual Studio に付いてくる、入っている Visual Studio の場所を調べる道具です。`-latest` でいちばん新しいもの、`-property installationPath` でその場所を表示します。
- **`Launch-VsDevShell.ps1`**：Developer PowerShell と同じ環境を、今の PowerShell に整えます。`-Arch amd64` で 64 ビット向けのコンパイラーを、`-HostArch amd64` で 64 ビットで動くコンパイラーを使います。`-SkipAutomaticLocation` は、今のフォルダーから動かないようにする指定です。

もう一度 `cl` を実行して、`for x64` と出ることを確かめます。

毎回打つのは面倒なので、PowerShell のプロファイル（`$PROFILE`）に関数として書いておくとよいでしょう（練習問題 1）。

### ビルドする

```powershell
cd $env:USERPROFILE\src\textkit
cmake --preset release --fresh
cmake --build --preset release --target textkit_c
```

- **`--fresh`**：前に 32 ビットのコンパイラーで configure していたら、そのときの設定（CMake のキャッシュ）を捨てて、configure をやり直します。
- **`--target textkit_c`**：DLL だけをビルドします。
- **`release`**：Debug でビルドした DLL は、Visual Studio のデバッグ用のランタイム（名前が `d` で終わる DLL）を使います。Release なら、第2章で Neovim のために入っているランタイムを使うので、Neovim と同じ条件で読み込めます。

`build\release\textkit_c.dll` ができます。外に見せた関数を確かめます。

```powershell
dumpbin /exports build\release\textkit_c.dll
```

`textkit_counter_add` などの 6 つの名前が、そのまま並んでいれば成功です。`extern "C"` を外してビルドし直すと、`?textkit_counter_add@@…` のような名前になることも確かめられます。

## 42.4 Neovim から呼ぶ

### 試してみる

まず、Neovim のコマンドラインから、少しだけ呼んでみます。textkit をビルドしたあとの PowerShell で Neovim を起動します。

```vim
:lua ffi = require("ffi")
:lua ffi.cdef("typedef struct textkit_counter textkit_counter; textkit_counter* textkit_counter_new(void); size_t textkit_counter_total(const textkit_counter*);")
:lua tk = ffi.load(vim.fs.joinpath(vim.env.USERPROFILE, "src/textkit/build/release/textkit_c.dll"))
:lua c = tk.textkit_counter_new()
:lua =tk.textkit_counter_total(c)
```

最後の行で `0ULL` と表示されます。`ULL` は、64 ビットの符号なしの整数（`size_t`）を LuaJIT が表す形です。

- **`ffi.cdef()`**：C の宣言を、C の書き方のまま LuaJIT に教えます。LuaJIT は、この宣言を頼りに、引数と戻り値を変換します。
- **`ffi.load()`**：DLL を読み込み、その中の関数を呼べるもの（C のライブラリの名前空間）を返します。パスを渡すと、そのファイルを読み込みます。
- **`tk.textkit_counter_new()`**：宣言した関数を、名前で呼びます。

試したら、`:restart` します。グローバル変数の `ffi`、`tk`、`c` を消すためと、この DLL のファイルを使用中のままにしないためです（42.6）。

### モジュールにする

自分の設定に `lua\my\textkit.lua` を作ります。

```lua
-- textkit の DLL（textkit_c.dll）を、LuaJIT の FFI で呼ぶ（第42章）
local M = {}

local ffi = require("ffi")

-- textkit_c.h の宣言を、C の書き方のまま LuaJIT に教える。
-- 同じ型を 2 回宣言するとエラーになるので、:Reload で読み込み直したときは飛ばす
if not pcall(ffi.typeof, "textkit_entry") then
  ffi.cdef([[
    typedef struct textkit_counter textkit_counter;
    typedef struct textkit_entry {
      const char* word;
      size_t len;
      size_t count;
    } textkit_entry;

    textkit_counter* textkit_counter_new(void);
    void textkit_counter_free(textkit_counter* counter);
    int textkit_counter_add(textkit_counter* counter, const char* text, size_t len);
    size_t textkit_counter_count(const textkit_counter* counter, const char* word, size_t len);
    size_t textkit_counter_total(const textkit_counter* counter);
    size_t textkit_counter_most_common(textkit_counter* counter, size_t n, textkit_entry* out);
  ]])
end

-- textkit をビルドしてできる DLL の場所
local function dll_path()
  return vim.fs.joinpath(vim.env.USERPROFILE, "src", "textkit", "build", "release", "textkit_c.dll")
end

-- 読み込んだ DLL。1 度読み込んだら、Neovim を終わるまで使う
local lib

-- DLL を読み込む。
-- ビルドしてできた DLL をそのまま読み込むと、Windows がそのファイルを使用中にして、
-- 次のビルドで上書きできなくなる。そこで、写しを作って、写しのほうを読み込む
local function load()
  if lib then
    return lib
  end
  local src = dll_path()
  local stat = vim.uv.fs_stat(src)
  if not stat then
    error(("textkit_c.dll がありません。textkit を release でビルドしてください: %s"):format(src), 0)
  end
  local dir = vim.fs.joinpath(vim.fn.stdpath("cache"), "textkit")
  vim.fn.mkdir(dir, "p")
  -- ビルドした時刻を名前に入れる。ビルドし直したら、別の写しになる
  local copy = vim.fs.joinpath(dir, ("textkit_c-%d.dll"):format(stat.mtime.sec))
  if not vim.uv.fs_stat(copy) then
    assert(vim.uv.fs_copyfile(src, copy))
  end
  lib = ffi.load(copy)
  return lib
end

-- 新しい textkit_counter を作る。Lua から使われなくなったら、textkit_counter_free() で消す
local function new_counter()
  local textkit = load()
  local counter = textkit.textkit_counter_new()
  if counter == nil then
    error("textkit_counter を作れませんでした", 0)
  end
  return ffi.gc(counter, textkit.textkit_counter_free)
end

--- バッファの単語を数え、多い順に n 個を返す
---@param buf integer バッファ番号（0 は今のバッファ）
---@param n integer
---@return { word: string, count: integer }[] words
---@return integer total 単語の総数
function M.most_common(buf, n)
  local textkit = load()
  local counter = new_counter()
  for _, line in ipairs(vim.api.nvim_buf_get_lines(buf, 0, -1, false)) do
    if textkit.textkit_counter_add(counter, line, #line) ~= 0 then
      error("textkit_counter_add が失敗しました", 0)
    end
  end

  local out = ffi.new("textkit_entry[?]", n)
  local got = tonumber(textkit.textkit_counter_most_common(counter, n, out))
  local words = {}
  for i = 0, got - 1 do
    -- word は counter の中の文字列を指している。counter が消える前に、Lua の文字列に写す
    table.insert(words, {
      word = ffi.string(out[i].word, tonumber(out[i].len)),
      count = tonumber(out[i].count),
    })
  end
  return words, tonumber(textkit.textkit_counter_total(counter))
end

return M
```

- **`ffi.cdef()` を 1 回だけにする**：同じ構造体を 2 回宣言すると、LuaJIT はエラーにします。第26章の `:Reload my.textkit` で読み込み直したときのために、`textkit_entry` がもう宣言されているかを `ffi.typeof()` で確かめ、宣言されていれば飛ばします。
- **`load()`**：DLL を、使うときに初めて読み込みます。`require("my.textkit")` しただけでは読み込みません。写しを作る理由は、42.6 で説明します。
- **`new_counter()`**：`ffi.gc()` で、counter が Lua から使われなくなったら `textkit_counter_free()` を呼ぶようにします（42.5）。
- **`textkit_counter_add(counter, line, #line)`**：Lua の文字列は、`const char*` の引数にそのまま渡せます。`#line` はバイトの数です。行を 1 つずつ渡しているのは、`word_counter::add()` が改行を単語の区切りにしないからです。
- **`ffi.new("textkit_entry[?]", n)`**：`textkit_entry` を `n` 個並べた配列を、Lua の側で確保します。`[?]` は、数をあとの引数で決める配列です。この配列は、Lua の側が持ち主で、使われなくなれば Lua が解放します。
- **`tonumber()`**：`size_t` の戻り値は、`0ULL` のような 64 ビットの整数のまま返ってきます。`for` の範囲や `%d` に使うために、Lua の数に直します。

### コマンドにする

`lua\my\commands.lua` に、`:TopWords` を加えます。

```lua
-- 今のバッファで多く使われている単語を、textkit の DLL で数えて表示する（第42章）
-- 例：:TopWords 5
vim.api.nvim_create_user_command("TopWords", function(opts)
  local n = tonumber(opts.args) or 10
  if n < 1 or n % 1 ~= 0 then
    vim.notify("数は 1 以上の整数で指定します", vim.log.levels.ERROR)
    return
  end
  local ok, words, total = pcall(require("my.textkit").most_common, 0, n)
  if not ok then
    vim.notify(words, vim.log.levels.ERROR)
    return
  end
  local lines = { ("単語の総数：%d"):format(total) }
  for i, item in ipairs(words) do
    table.insert(lines, ("%2d. %s（%d 回）"):format(i, item.word, item.count))
  end
  vim.notify(table.concat(lines, "\n"))
end, { nargs = "?", desc = "多く使われている単語を、textkit の DLL で数える" })
```

`require("my.textkit")` はコマンドの関数の中で行うので、起動のときには DLL も FFI も読み込まれません（第40章）。

C++ のファイルを開いて、`:TopWords 5` を実行すると、多く使われている単語が 5 つ表示されます。

## 42.5 メモリーの持ち主と生きている間

FFI では、C++ の側と Lua の側のメモリーが、同じプロセスの中で混ざります。42.2 の表の決まりを、Lua の側でどう守っているかを確かめます。

| もの | Lua の側でのしかた | C++ にたとえると |
|---|---|---|
| `textkit_counter` | `ffi.gc(counter, textkit_counter_free)` で、使われなくなったら DLL に解放させる | `std::unique_ptr<textkit_counter, decltype(&textkit_counter_free)>` |
| 渡す文字列 | Lua の文字列をそのまま渡す。DLL は呼ばれている間だけ読む | `std::string_view` を渡す |
| `textkit_entry` の配列 | `ffi.new()` で Lua の側に確保する | 呼ぶ側の `std::vector<textkit_entry>` |
| `word` が指す文字列 | `ffi.string()` で、すぐに Lua の文字列に写す | 中を指す `string_view` を、`std::string` に写す |

いちばん間違えやすいのは、最後の行です。`out[i].word` は、counter の中の `common` を指しているだけです。counter が解放されたり、次に `textkit_counter_most_common()` を呼んだりすると、指す先は消えます。C++ で言えば、ダングリングポインターになります。`most_common()` の中で、counter が生きている間に `ffi.string()` で写しているのはこのためです。

`ffi.gc()` で付けた解放の関数は、Lua のガベージコレクターが動いたときに呼ばれます。C++ のデストラクターと違い、変数がスコープを出た瞬間には呼ばれません。すぐに解放したいときは、`textkit.textkit_counter_free(ffi.gc(counter, nil))` のように、解放の関数を外してから自分で呼びます。

## 42.6 DLL のファイルが使用中になる

Windows は、プログラムが読み込んでいる DLL のファイルを、使用中にします。使用中のファイルは、上書きも削除もできません。

`build\release\textkit_c.dll` をそのまま `ffi.load()` すると、textkit を直してビルドし直したときに、リンカーが DLL を書き出せずに失敗します。LuaJIT には、読み込んだ DLL を外す方法が無いので、Neovim を終わるまで、使用中のままです。

`textkit.lua` の `load()` は、これを避けるために、DLL の写しを Neovim のキャッシュのフォルダー（`stdpath("cache")` の `textkit\`）に作って、写しのほうを読み込みます。写しの名前には、元の DLL を書き出した時刻を入れます。

- ビルドの出力の `textkit_c.dll` は使用中にならないので、Neovim を開いたまま、何度でもビルドし直せます。
- ビルドし直した DLL を使うには、`:restart` します。新しい時刻の写しができて、それが読み込まれます。

写しは、使い終わっても残ります。ときどき、キャッシュのフォルダーの `textkit\` を空にします（練習問題 4）。

## 42.7 FFI の危うさ

FFI は、Lua の中で、C のポインターをそのまま扱います。Lua の普通のエラーとは違い、間違えると Neovim が落ちます。

- **宣言が DLL と合っていない**：たとえば `ffi.cdef()` で、`textkit_counter_add()` の引数の順番を間違えても、LuaJIT は気付きません。DLL には型の情報が無いからです。間違った値が渡り、落ちたり、おかしな結果になったりします。`textkit_c.h` を直したら、`textkit.lua` の宣言も必ず同じに直します。
- **解放したものを使う、2 回解放する**：`ffi.gc()` を付けたものを自分でも `textkit_counter_free()` すると、2 回解放することになります。
- **例外**：C++ の例外が DLL の外に出ると、Neovim が落ちます。42.2 で、すべての関数で受け止めたのはこのためです。

Neovim が落ちると、保存していない変更は失われます。FFI のコードを試すときは、先に `:wall` で保存しておきます。

## 42.8 設計メモ

自分の設定に `DESIGN.md` はありませんが、textkit の C の API には、使う人のための決まりが要ります。`textkit_c.h` のコメントに書いた決まりを、まとめておきます。

- C の API の関数は `textkit_` で始め、`extern "C"` にする。C++ の型（`std::string` など）を引数にも戻り値にも使わない。
- 文字列は `const char*` と長さの組で受け取る。NUL で終わることを前提にしない。
- 確保した側が解放する。DLL が確保したものには、解放する関数を用意する。
- DLL が持っている文字列を指すポインターを返すときは、いつまで使えるかをヘッダーのコメントに書く。
- 例外を外に出さない。失敗は戻り値で知らせる。
- `textkit_c.h` を変えたら、`lua\my\textkit.lua` の `ffi.cdef()` も同じに変える。

## 42.9 読まないもの

- **Lua の C モジュール**：Lua の C API（`lua_State`）で書いた DLL を `lua\` の下に置くと、`require()` で読み込めます（`:help lua-module-load`）。Lua のテーブルを C の側で直接作れますが、C の側に Lua のことを書く必要があります。
- **`ffi.metatype()`**：C の構造体に、Lua のメソッドを付けられます。`counter:add(line)` のように書けるようになりますが、この章の規模では、関数のままで足ります。
- **コールバック**：Lua の関数を C の関数ポインターとして DLL に渡すこともできます。生きている間の管理がさらに難しくなるので、使いません。
- **プラグインで DLL を配る**：プラグインが DLL を使うときは、利用者のパソコンでビルドするか、ビルド済みの DLL をダウンロードさせる必要があります。第21章の blink.cmp は、Rust で書いた部品を、ビルド済みのものとしてダウンロードしています。cxxkit.nvim は外部の道具を `vim.system()` で動かす作りなので、DLL は使いません。
- **Linux の共有ライブラリ**：Linux では `libtextkit_c.so` ができ、`ffi.load()` に `.so` のパスを渡せば同じように使えます。

## 42.10 試す

### DLL を作る

1. textkit に `include\textkit\textkit_c.h` と `src\textkit_c.cpp` を作り、`CMakeLists.txt` に 42.2 の行を加えます。
2. 42.3 のとおりに、64 ビットの Developer PowerShell で `cl` が `for x64` と出ることを確かめ、`release` でビルドします。
3. `dumpbin /exports build\release\textkit_c.dll` で、6 つの関数の名前を確かめます。

### Neovim から呼ぶ

1. 42.4 の「試してみる」の 5 行を実行し、`0ULL` と表示されることを確かめて、`:restart` します。
2. 自分の設定に `lua\my\textkit.lua` を作り、`lua\my\commands.lua` に `:TopWords` を加えて、`:restart` します。
3. textkit の `src\word_counter.cpp` を開いて、`:TopWords 5` を実行します。
4. Neovim を開いたまま、textkit をビルドし直せることを確かめます（`src\textkit_c.cpp` のコメントを 1 行変えて、`cmake --build --preset release --target textkit_c`）。

### Git に記録する

textkit のフォルダーで記録します。

```powershell
git add include/textkit/textkit_c.h src/textkit_c.cpp CMakeLists.txt
git commit -m "C の API と DLL（textkit_c）を加える"
```

自分の設定も、同じように記録しておきます。

## 42.11 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `ffi.load()` で「有効な Win32 アプリケーションではありません」と出る | DLL が 32 ビットで作られている。42.3 のとおり、`cl` が `for x64` と出る環境で `--fresh` を付けて configure し直す |
| `ffi.load()` で「指定されたモジュールが見つかりません」と出る | DLL のパスが違うか、DLL が使うランタイムの DLL が見つからない。Debug でビルドしていれば、`release` でビルドし直す |
| `textkit_c.dll がありません` と出る | textkit を `release` でビルドしていない。`build\release\textkit_c.dll` があるかを確かめる |
| `cannot resolve symbol 'textkit_counter_new'` のように出る | DLL に、その名前の関数が無い。`extern "C"` か `TEXTKIT_C_API` が付いていない。`dumpbin /exports` で名前を確かめる |
| `attempt to redefine 'textkit_entry'` と出る | `ffi.cdef()` を 2 回実行した。`textkit.lua` の `pcall(ffi.typeof, …)` の確かめを消していないかを見る。試してみるときに宣言したなら `:restart` する |
| ビルドで `LNK1104: ファイル 'textkit_c.dll' を開くことができません` と出る | Neovim が、ビルドの出力の DLL を直接読み込んでいる。42.4 の「試してみる」のあとなら `:restart` する |
| `:TopWords` の結果が、ビルドし直す前と変わらない | 読み込んだ DLL は、Neovim を終わるまで替わらない。`:restart` する |
| Neovim が突然終わる | `ffi.cdef()` の宣言が `textkit_c.h` と合っていないか、解放したものを使っている。42.7 を見直す |
| `module 'ffi' not found` と出る | LuaJIT ではない Lua で作られた Neovim を使っている。`:lua print(jit and jit.version)` で確かめる（第40章） |

## まとめ

- LuaJIT の FFI を使うと、DLL の中の C の関数を、Lua から直接呼べます。プロセスを起動しないので、小さな処理を何度も呼ぶのに向いています。
- C++ のライブラリは、`extern "C"` の関数で包んで C の API にします。中身を見せない型、`const char*` と長さの組、例外を外に出さないこと、が決まりです。
- メモリーは確保した側が解放します。Lua の側では `ffi.gc()` で解放を DLL に任せ、DLL が持つ文字列は `ffi.string()` ですぐに写します。
- Neovim は 64 ビットなので、DLL も 64 ビットで作ります。Developer PowerShell は、既定では 32 ビット向けのコンパイラーを使います。
- Windows は読み込んだ DLL を使用中にするので、写しを読み込んで、ビルドし直せるようにしました。
- FFI の宣言の誤りは、Neovim を落とします。宣言はヘッダーと必ず同じにします。

次の第43章では、向きを逆にして、C++ のプログラムから Neovim を操作します。

## 練習問題

1. 42.3 の 64 ビットの Developer PowerShell を開く 2 行を、`$PROFILE` に `vsdev64` という関数として書いてください。
2. `textkit.lua` に、バッファの中の 1 つの単語の出現回数を返す `M.count(buf, word)` を加えてください。
3. `:TopWords` と同じことを、Lua だけで書いた関数（`line:gmatch("%S+")` で単語を取り出し、テーブルで数える）を作り、第40章の `:Measure` で、FFI の版と速さを比べてください。どちらが速いかは、測る前に予想してから確かめます。
4. `stdpath("cache")` の `textkit\` にたまった古い写しを消す `:TextkitClean` を書いてください。今読み込んでいる写しは消せないことにも注意します。
5. `textkit_counter_most_common()` が、`word` の指す文字列を counter の中に取っておかずに、`most_common()` の戻り値の `vector` の中を指させていたとします。何が起きるでしょうか。

（答えの例：1. `function vsdev64 { $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath; & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation }`。`notepad $PROFILE` で開いて書き、PowerShell を開き直す／2. `most_common()` と同じように counter を作って行を加え、最後に `return tonumber(textkit.textkit_counter_count(counter, word, #word))` とする／3. 結果は、行の数や長さ、単語の種類の数で変わる。FFI の版は、行ごとに DLL の関数を 1 回呼ぶ。Lua の版は、呼び出しの手間は無いが、単語ごとに Lua の文字列を作る。どちらかに決めつけず、測った数で判断するのが第40章の考え方／4. `vim.fs.dir()` で `textkit\` の中の `textkit_c-*.dll` を集め、`vim.uv.fs_unlink()` で消す。今読み込んでいる写しは Windows が使用中にしているので、`fs_unlink()` は失敗する。失敗は無視してよい。読み込んでいる写しの名前を `textkit.lua` に覚えておき、それを飛ばすとさらによい／5. `vector` は関数から戻るときに消えるので、`word` は解放されたメモリーを指す。Lua の側で `ffi.string()` で写すときに、おかしな文字列が返ったり、Neovim が落ちたりする。たまたま正しく見えることもあるので、気付きにくい）

## 参照した情報源

- `:help lua-luajit`、`:help lua-module-load`、`:help uv.fs_copyfile()`、`:help uv.fs_stat()`、`:help stdpath()`
- LuaJIT 2.1 のドキュメント（`doc/ext_ffi_api.html`、`doc/ext_ffi_semantics.html`）：`ffi.cdef()`、`ffi.load()`（パスを渡すとそのファイルを読み込むこと）、`ffi.new()`、`ffi.gc()`（解放の関数と、`nil` で外すこと）、`ffi.string()`（長さを渡すと NUL で終わらなくてよいこと）、Lua の文字列から `const char *` への変換、64 ビットの整数が cdata になること、cdata のガベージコレクション
- Microsoft のドキュメント「Visual Studio Developer Command Prompt and Developer PowerShell」：既定のアーキテクチャーが x86 であること、`Launch-VsDevShell.ps1` の `-Arch`、`-HostArch`、`-SkipAutomaticLocation`
- textkit の DLL と C の API は、Linux の g++ で共有ライブラリとしてビルドし、Python の ctypes から 6 つの関数を呼んで動きを確かめた。Windows の MSVC でのビルドと、Neovim の FFI からの呼び出しは未確認
