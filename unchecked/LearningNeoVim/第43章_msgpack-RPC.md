# 第43章 msgpack-RPC

> **この章のねらい**：Neovim の外で動く C++ のプログラムから、Neovim の API を呼んでバッファに書き込みます。Neovim が外に開いている RPC の入り口（アドレス）と、そこで話される msgpack-RPC の形を理解し、C++ で最小のクライアントを書きます。

第42章では、Neovim の Lua から、C++ で作った DLL を呼びました。この章では向きを逆にして、C++ のプログラムのほうから Neovim を操作します。

これまで Lua で使ってきた `vim.api.nvim_buf_set_lines()` などの API は、Neovim の外のプログラムからも呼べます。そのための決まりが **msgpack-RPC** です。この章の終わりには、textkit で数えた単語の一覧を、C++ のプログラムが Neovim の新しいバッファに書き込むようになります。

## 43.1 API と RPC

Neovim の API は、`nvim_` で始まる関数の集まりです（`:help api`）。第16章から使ってきた `vim.api.nvim_create_buf()` や `vim.api.nvim_buf_set_lines()` は、この API を Lua から呼ぶ入り口でした。

同じ API は、**RPC**（Remote Procedure Call）でも呼べます。外のプログラムが、関数の名前と引数を Neovim に送ると、Neovim がその関数を実行して、結果を送り返します。

| 呼ぶところ | 書き方 |
|---|---|
| Neovim の中の Lua | `vim.api.nvim_buf_set_lines(0, 0, -1, true, { "hello" })` |
| Neovim の外のプログラム | `"nvim_buf_set_lines"` という名前と、引数 `0, 0, -1, true, { "hello" }` を送る |

`:help api` によると、RPC は Neovim をプログラムから操作する主な方法です。GUI のフロントエンドや、`nvr` のような道具、そして Neovim 自身も、この方法でほかの Neovim を操作します。

### 変わらない約束

外のプログラムから API を使うとき、Neovim の版が上がって関数が変わってしまうと困ります。`:help api-contract` には、次の約束が書かれています。

- 一度リリースされた関数の引数と戻り値は変わらない。ただし、マップに項目が足されたり、最後に `opts` の引数が足されたりすることはある。
- 古くなった（deprecated）関数も、Neovim 2.0 までは消さない。
- `nvim__` のように下線が 2 つ続く関数と、`:help` に書かれていない関数は、この約束に含まれない。

この章で使う `nvim_create_buf()`、`nvim_buf_set_lines()`、`nvim_open_win()`、`nvim_echo()`、`nvim_get_api_info()` は、どれも約束に含まれる関数です。

## 43.2 Neovim のアドレス

RPC で話すには、相手の Neovim の入り口（アドレス）を知る必要があります。

### v:servername

Neovim は、起動するたびに RPC のサーバーを 1 つ開きます（`:help rpc-connecting`）。そのアドレスは `v:servername` に入っています。

```vim
:echo v:servername
```

Windows では、`//./pipe/nvim.12345.0` のような**名前つきパイプ**のアドレスが表示されます。真ん中の数字はプロセスの番号なので、起動するたびに変わります。Linux や macOS では、`stdpath("run")` のフォルダーの中の `nvim.12345.0` のような、ソケットのファイルのパスになります（`:help serverstart()`）。

### アドレスを決めて起動する

決まったアドレスで起動したいときは、`--listen` を付けます（`:help --listen`）。

```powershell
nvim --listen //./pipe/demo
```

起動したあとで入り口を増やすには `serverstart()`、今開いている入り口を見るには `serverlist()` を使います（`:help serverstart()`）。

### $NVIM

Neovim の中の端末（`:terminal`、第25章）や、`jobstart()` で起動したプログラムには、環境変数 `NVIM` に `v:servername` の値が入ります（`:help $NVIM`）。そこで動くプログラムは、自分を起動した Neovim のアドレスを、この変数から知ることができます。

`vim.system()`（第30章）は少し違います。`:help vim.system()` によると、`env` を渡したときは `NVIM` が入りますが、`env` を渡さないときは `NVIM` を外した環境で起動します。この章では、`vim.system()` から起動するときにアドレスを引数で渡します（43.8）。

### TCP は使わない

`--listen 127.0.0.1:6666` のように `:` を含むアドレスを渡すと、パイプではなく TCP で待ち受けます。`:help rpc-connecting` には、ローカルの TCP はパイプよりも安全性が低く、リモートでコードを実行される弱点につながることがある、と書かれています。

RPC でつないできた相手は、どの API 関数でも呼べます（`:help channel-rpc`）。API にはファイルを書いたり、外部のコマンドを動かしたりする関数もあるので、入り口につなげる人は、その Neovim で何でもできることになります。この本では、パイプだけを使います。

## 43.3 Neovim 同士で試す

C++ を書く前に、Neovim 同士で RPC を試します。Neovim は、ほかの Neovim の RPC のクライアントにもなれます。

### --remote で操作する

PowerShell を 2 つ開きます。1 つ目で、アドレスを決めて Neovim を起動します。

```powershell
nvim --listen //./pipe/demo
```

2 つ目の PowerShell から、1 つ目の Neovim を操作します（`:help clientserver`）。

```powershell
nvim --server //./pipe/demo --remote README.md
nvim --server //./pipe/demo --remote-send ":echo 'hello'<CR>"
nvim --server //./pipe/demo --remote-expr "bufname()"
```

1 行目は、1 つ目の Neovim で `README.md` を開きます。2 行目は、キーを送ります。`<CR>` のような書き方が使え、送ったキーにはキーマップが効きません。3 行目は、式を 1 つ目の Neovim で評価して、結果をこちらに表示します。ここでは、1 行目で開いた `README.md` が表示されます。

### Lua から API を呼ぶ

次は、API の関数を直接呼びます。2 つ目の PowerShell で、もう 1 つ Neovim を起動し、次の行を 1 行ずつ実行します。

```vim
:lua chan = vim.fn.sockconnect("pipe", "//./pipe/demo", { rpc = true })
:lua vim.rpcrequest(chan, "nvim_buf_set_lines", 0, 0, -1, true, { "別の Neovim から書きました" })
:lua vim.print(vim.rpcrequest(chan, "nvim_buf_get_lines", 0, 0, -1, true))
:lua vim.fn.chanclose(chan)
```

`sockconnect()` は、パイプにつないで**チャネル**の番号を返します（`:help sockconnect()`）。`rpc = true` を付けると、そのチャネルで msgpack-RPC を話します。`chan` は、行をまたいで使うためのグローバル変数で、試すためだけのものです。

`vim.rpcrequest()` は、関数の名前と引数を送り、結果が返るまで待ちます（`:help vim.rpcrequest()`）。2 行目で、1 つ目の Neovim の今のバッファの中身が置き換わります。3 行目は、それを読み返して表示します。

`vim.rpcrequest(chan, "nvim_buf_set_lines", …)` は、1 つ目の Neovim の中で `vim.api.nvim_buf_set_lines(…)` を実行したのと同じ結果になります。引数の意味も同じで、行の番号は 0 から数え、終わりは含みません（`:help api-indexing`）。

Vimscript の `rpcrequest()` と `rpcnotify()` は、0.13 で古いものになりました（`:help deprecated-0.13`）。Lua の `vim.rpcrequest()` と `vim.rpcnotify()` を使います。

## 43.4 msgpack-RPC の形

`vim.rpcrequest()` の向こうで、何が送られているのかを見ます。C++ で同じものを送るためです。

### msgpack

**msgpack**（MessagePack）は、JSON に似た値を、バイト列で表す書き方です。JSON と同じく、配列とマップ（キーと値の組）を入れ子にできます。

| msgpack の型 | 例 | Neovim の API での型（`:help api-types`） |
|---|---|---|
| nil | `nil` | Nil |
| boolean | `true` | Boolean |
| integer | `-1`、`200` | Integer（64 ビットの符号つき整数） |
| float | `3.5` | Float |
| str | `"hello"` | String |
| array | `[1, "a"]` | Array |
| map | `{"split": "right"}` | Dict |
| ext | 型の番号とバイト列 | Buffer、Window、Tabpage |

JSON との違いは、文字ではなくバイトで書くところです。値の先頭の 1 バイトが型を表し、小さな値ほど短く書けます。たとえば `5` は `05` の 1 バイト、`"abc"` は長さ 3 の文字列を表す `a3` に続けて `61 62 63` の 4 バイトです。

### 3 種類のメッセージ

msgpack-RPC のメッセージは、msgpack の配列です。先頭の数が種類を表します。

| 種類 | 形 | 向き |
|---|---|---|
| 要求 | `[0, 番号, 関数の名前, 引数の配列]` | 呼ぶ側から、呼ばれる側へ |
| 応答 | `[1, 番号, 失敗, 結果]` | 呼ばれる側から、呼ぶ側へ |
| 通知 | `[2, 名前, 引数の配列]` | どちらからでも。応答は返らない |

要求の番号は、呼ぶ側が決めます。応答には同じ番号が付いて返るので、どの要求への応答かが分かります。

応答の「失敗」は、成功したときは `nil` です。失敗したときは `[種類, 説明]` の配列になり、「結果」が `nil` になります。種類は、Neovim のソースでは 0 が Exception（実行中の失敗）、1 が Validation（引数の誤り）です。種類の番号は、`nvim_get_api_info()` が返す情報の `error_types` にも入っています（`:help api-metadata`）。

`:help api` の Ruby の例は、`[0, 0, 'nvim_command', ['echo "hello world!"']]` を送っています。番号 0 の要求で、`nvim_command` を引数 1 つで呼ぶ、という意味です。`echo 1` を送る場合、バイト列は次のようになります。

| バイト | 意味 |
|---|---|
| `94` | 4 つの要素の配列 |
| `00` | 0（要求） |
| `00` | 0（番号） |
| `ac` と 12 バイト | 長さ 12 の文字列 `nvim_command` |
| `91` | 1 つの要素の配列（引数） |
| `a6` と 6 バイト | 長さ 6 の文字列 `echo 1` |

### バッファの番号は ext で届く

`nvim_create_buf()` はバッファの番号を返しますが、RPC では整数ではなく msgpack の **ext** 型で届きます（`:help api-types`）。ext は、型の番号とバイト列の組で、Neovim はバッファを 0、ウィンドウを 1、タブページを 2 にしています。バイト列は、番号を msgpack で書いたものです。バッファ 3 なら、`d4 00 03` の 3 バイトになります。

受け取った ext は、そのまま送り返せば、Neovim はバッファとして受け取ります。また、バッファを受け取る引数には、整数を渡してもかまいません。

### Neovim の決まり

`:help msgpack-rpc` には、Neovim が msgpack-RPC の仕様に加えている決まりが 2 つ書かれています。

1. 応答は、要求と逆の順番で返す（後に受け取った要求から先に答える）。
2. Neovim は、届いた要求と通知を、届いた順に処理する。

この章のクライアントは、要求を 1 つ送ったら、その応答が来るまで次を送りません。この形なら、1 つ目の決まりを気にする必要はありません。

## 43.5 C++ で msgpack を読み書きする

C++ から msgpack を扱うライブラリはありますが、この章では、必要なところだけを自分で書きます。100 行ほどで書けて、何が送られているのかがよく分かるからです。

textkit に、`nvimrpc` という小さなライブラリを加えます。

| ファイル | 中身 |
|---|---|
| `include\nvimrpc\msgpack.h`、`src\nvimrpc\msgpack.cpp` | msgpack の値と、読み書き |
| `include\nvimrpc\client.h`、`src\nvimrpc\client.cpp` | Neovim につないで、API を呼ぶ |

### 値の型

`include\nvimrpc\msgpack.h` です。

```cpp
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace nvimrpc {

class value;

// msgpack の配列とマップ。マップは順序を保つため、キーと値の組の並びで持つ。
using array = std::vector<value>;
using map = std::vector<std::pair<value, value>>;

// msgpack の EXT 型。Neovim はバッファ、ウィンドウ、タブページをこれで送る。
// type は 0 がバッファ、1 がウィンドウ、2 がタブページ（:help api-types）。
// data は、番号を msgpack で書いたバイト列そのもの。
struct ext {
    std::int8_t type = 0;
    std::string data;
};

// msgpack で表せる値のひとつ。Neovim の API の Object に当たる。
class value {
public:
    using storage =
        std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, array, map, ext>;

    value() : v_(nullptr) {}
    value(std::nullptr_t) : v_(nullptr) {}
    value(bool b) : v_(b) {}
    value(int i) : v_(std::int64_t{i}) {}
    value(std::int64_t i) : v_(i) {}
    value(double d) : v_(d) {}
    value(const char* s) : v_(std::string(s)) {}
    value(std::string s) : v_(std::move(s)) {}
    value(std::string_view s) : v_(std::string(s)) {}
    value(array a) : v_(std::move(a)) {}
    value(map m) : v_(std::move(m)) {}
    value(ext e) : v_(std::move(e)) {}

    [[nodiscard]] bool is_nil() const { return std::holds_alternative<std::nullptr_t>(v_); }

    // 型が合わなければ std::bad_variant_access を投げる。
    template <class T>
    [[nodiscard]] const T& as() const
    {
        return std::get<T>(v_);
    }

    // 型が合えばその値へのポインタ、合わなければ nullptr を返す。
    template <class T>
    [[nodiscard]] const T* get_if() const
    {
        return std::get_if<T>(&v_);
    }

    // マップのとき、文字列のキー key に対応する値を返す。なければ nullptr。
    [[nodiscard]] const value* find(std::string_view key) const;

    [[nodiscard]] const storage& raw() const { return v_; }

private:
    storage v_;
};

// 読み取れないデータに出会ったときに投げる。
class decode_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// v を msgpack のバイト列にして out の後ろに足す。
void encode(const value& v, std::string& out);

// bytes の先頭から値をひとつ読む。読めたら値を返し、使ったバイト数を used に入れる。
// バイトが足りないときは std::nullopt を返す（続きを受け取ってから、もう一度呼ぶ）。
// 形の壊れたデータには decode_error を投げる。
[[nodiscard]] std::optional<value> try_decode(std::string_view bytes, std::size_t& used);

} // namespace nvimrpc
```

`value` は、msgpack のどの型の値でも持てるように、`std::variant` を使っています。`array` は `value` の `vector`、`map` はキーと値の組の `vector` です。`std::map` にしないのは、msgpack のマップのキーが文字列とは限らず、並び順も保ちたいからです。

`value` は `int`、`bool`、`const char*`、`array` などから暗黙に作れるようにしました。そのため、引数の配列を `{buf, 0, -1, true, lines}` のように書けます。

### 書く

整数を書く部分を見ます（`src\nvimrpc\msgpack.cpp`）。

```cpp
void encode_int(std::int64_t i, std::string& out)
{
    if (i >= 0) {
        const auto u = static_cast<std::uint64_t>(i);
        if (u <= 0x7f) {
            put_byte(out, static_cast<unsigned>(u)); // positive fixint
        } else if (u <= 0xff) {
            put_byte(out, 0xcc);
            put_be(out, u, 1);
        } else if (u <= 0xffff) {
            put_byte(out, 0xcd);
            put_be(out, u, 2);
        } else if (u <= 0xffff'ffff) {
            put_byte(out, 0xce);
            put_be(out, u, 4);
        } else {
            put_byte(out, 0xcf);
            put_be(out, u, 8);
        }
        return;
    }
    const auto u = static_cast<std::uint64_t>(i); // 2 の補数のビット列
    if (i >= -32) {
        put_byte(out, static_cast<unsigned>(u & 0xff)); // negative fixint
    } else if (i >= std::numeric_limits<std::int8_t>::min()) {
        put_byte(out, 0xd0);
        put_be(out, u, 1);
    } else if (i >= std::numeric_limits<std::int16_t>::min()) {
        put_byte(out, 0xd1);
        put_be(out, u, 2);
    } else if (i >= std::numeric_limits<std::int32_t>::min()) {
        put_byte(out, 0xd2);
        put_be(out, u, 4);
    } else {
        put_byte(out, 0xd3);
        put_be(out, u, 8);
    }
}
```

0 から 127 までは、その値の 1 バイトだけです。それより大きければ、型を表す 1 バイト（`cc` なら 8 ビット、`cd` なら 16 ビット）に続けて、値を上位のバイトから順に（ビッグエンディアンで）書きます。負の数も、-32 までは 1 バイトです。Windows のパソコンはメモリーの上で下位のバイトから並べる（リトルエンディアン）ので、`memcpy()` ではなく、`put_be()` でバイトを並べ直しています。

文字列、配列、マップ、ext も同じように、長さに合わせて型のバイトを選び、続けて中身を書きます。

### 読む

読むほうには、書くほうに無い問題が 1 つあります。パイプから届くバイトは、メッセージの区切りとは関係なく、途中で切れて届くことがあります。届いた分だけでは値を読み切れないことがあるのです。

そこで、読む関数 `try_decode()` は、バイトが足りないときに `std::nullopt` を返すようにしました。

```cpp
std::optional<value> try_decode(std::string_view bytes, std::size_t& used)
{
    reader r(bytes);
    try {
        auto v = decode_value(r, 0);
        used = r.pos();
        return v;
    } catch (const need_more&) {
        return std::nullopt;
    }
}

} // namespace nvimrpc
```

`decode_value()` は、先頭の 1 バイトで型を見分けて、中身を読みます。

```cpp
value decode_value(reader& r, int depth)
{
    if (depth > 100) {
        throw decode_error("入れ子が深すぎます");
    }
    const unsigned b = r.byte();
    if (b <= 0x7f) {
        return std::int64_t{b}; // positive fixint
    }
    if (b >= 0xe0) {
        return std::int64_t{static_cast<std::int8_t>(b)}; // negative fixint
    }
    if ((b & 0xe0) == 0xa0) {
        return r.take(b & 0x1f); // fixstr
    }
    if ((b & 0xf0) == 0x90) {
        return decode_array(r, b & 0x0f, depth);
    }
    if ((b & 0xf0) == 0x80) {
        return decode_map(r, b & 0x0f, depth);
    }
    switch (b) {
    case 0xc0: return nullptr;
    case 0xc2: return false;
    case 0xc3: return true;
    // bin は文字列として扱う
    case 0xc4: return r.take(r.be(1));
    case 0xc5: return r.take(r.be(2));
    case 0xc6: return r.take(r.be(4));
    case 0xc7: return decode_ext(r, r.be(1));
    case 0xc8: return decode_ext(r, r.be(2));
    case 0xc9: return decode_ext(r, r.be(4));
    case 0xca: return static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(r.be(4))));
    case 0xcb: return std::bit_cast<double>(r.be(8));
    case 0xcc: return std::int64_t(r.be(1));
    case 0xcd: return std::int64_t(r.be(2));
    case 0xce: return std::int64_t(r.be(4));
    case 0xcf: return to_int64(r.be(8));
    case 0xd0: return to_signed(r.be(1), 1);
    case 0xd1: return to_signed(r.be(2), 2);
    case 0xd2: return to_signed(r.be(4), 4);
    case 0xd3: return to_signed(r.be(8), 8);
    case 0xd4: return decode_ext(r, 1);
    case 0xd5: return decode_ext(r, 2);
    case 0xd6: return decode_ext(r, 4);
    case 0xd7: return decode_ext(r, 8);
    case 0xd8: return decode_ext(r, 16);
    case 0xd9: return r.take(r.be(1));
    case 0xda: return r.take(r.be(2));
    case 0xdb: return r.take(r.be(4));
    case 0xdc: return decode_array(r, r.be(2), depth);
    case 0xdd: return decode_array(r, r.be(4), depth);
    case 0xde: return decode_map(r, r.be(2), depth);
    case 0xdf: return decode_map(r, r.be(4), depth);
    default: throw decode_error("知らない msgpack の型です: " + std::to_string(b));
    }
}
```

`reader` は、足りないバイトを読もうとすると `need_more` を投げます。`try_decode()` がそれを受けて `std::nullopt` にします。読み終えたときは、使ったバイトの数を `used` に入れるので、呼ぶ側はそこまでを捨てて、残りを次のメッセージの始まりとして扱えます。

`depth` は入れ子の深さです。おかしなデータで、関数の呼び出しが深くなりすぎないようにしています。

## 43.6 Neovim につなぐ

### client

`include\nvimrpc\client.h` です。

```cpp
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nvimrpc/msgpack.h"

namespace nvimrpc {

// Neovim が API の呼び出しを失敗として返したときに投げる。
// type は 0 が Exception、1 が Validation（引数の誤り）。
class rpc_error : public std::runtime_error {
public:
    rpc_error(std::int64_t type, const std::string& message)
        : std::runtime_error(message), type_(type)
    {
    }
    [[nodiscard]] std::int64_t type() const { return type_; }

private:
    std::int64_t type_;
};

// つながりが切れた、つなげなかった、などのときに投げる。
class connection_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Neovim の RPC サーバーにつないで、API を呼ぶ。
// 要求をひとつ送って、その応答が届くまで待つ、いちばん簡単な形だけを持つ。
class client {
public:
    // address は v:servername の値。次の 2 とおりを受け付ける。
    //   名前つきパイプ：Windows の //./pipe/nvim.1234.0、Linux などのソケットのパス
    //   TCP：127.0.0.1:6666 のように、最後の ":" の後ろがポート番号
    explicit client(std::string_view address);
    ~client();

    client(const client&) = delete;
    client& operator=(const client&) = delete;

    // API 関数 method を引数 params で呼び、戻り値を返す。
    // Neovim が失敗を返したら rpc_error を投げる。
    value request(std::string_view method, array params);

private:
    value read_message();

    class connection;
    std::unique_ptr<connection> conn_;
    std::uint32_t next_id_ = 0;
    std::string received_; // 受け取ったが、まだ読んでいないバイト
};

// Neovim から返ってきたバッファなどの EXT の値を、番号（整数）に直す。
// EXT でも整数でもなければ std::invalid_argument を投げる。
[[nodiscard]] std::int64_t handle_of(const value& v);

} // namespace nvimrpc
```

`client` は、作るときに Neovim につなぎ、`request()` で API の関数を 1 つ呼びます。OS ごとに違う「つながり」の部分は、`client.cpp` の中の `connection` クラスに閉じ込めました。

### パイプを開く

Windows の名前つきパイプは、普通のファイルと同じく `CreateFileW()` で開き、`WriteFile()` と `ReadFile()` で読み書きできます。

```cpp
    void open_pipe(std::string_view address)
    {
        // //./pipe/nvim.1234.0 を \\.\pipe\nvim.1234.0 に直し、UTF-16 にして開く
        std::string path(address);
        for (auto& c : path) {
            if (c == '/') {
                c = '\\';
            }
        }
        const int len = MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()),
                                            nullptr, 0);
        std::wstring wpath(static_cast<std::size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), wpath.data(),
                            len);
        pipe_ = CreateFileW(wpath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            0, nullptr);
        if (pipe_ == INVALID_HANDLE_VALUE) {
            throw connection_error("パイプを開けませんでした: " + std::string(address)
                                   + "（エラー " + std::to_string(GetLastError()) + "）");
        }
    }
```

`v:servername` は `//./pipe/nvim.12345.0` のように `/` で書かれているので、Windows の書き方の `\\.\pipe\nvim.12345.0` に直してから開きます。パスは UTF-8 の文字列で受け取り、`CreateFileW()` に渡すために UTF-16 に変えています。

`client.cpp` には、このほかに TCP でつなぐ部分と、Linux や macOS のソケットにつなぐ部分があります。この本の手順では使いませんが、練習問題の 4 と、Linux で動きを確かめるために入れてあります。

### 要求を送り、応答を待つ

```cpp
value client::request(std::string_view method, array params)
{
    const std::uint32_t id = next_id_++;

    // 要求は [0, 番号, メソッド名, 引数の配列]
    std::string bytes;
    encode(array{0, static_cast<std::int64_t>(id), std::string(method), std::move(params)}, bytes);
    conn_->write_all(bytes);

    // 自分の番号の応答が来るまで読む
    for (;;) {
        const value msg = read_message();
        const auto& a = msg.as<array>();
        const auto type = a.at(0).as<std::int64_t>();

        if (type == 1 && a.at(1).as<std::int64_t>() == id) {
            // 応答は [1, 番号, 失敗, 結果]。失敗は nil か [種類, 説明]
            const value& err = a.at(2);
            if (!err.is_nil()) {
                const auto& e = err.as<array>();
                throw rpc_error(e.at(0).as<std::int64_t>(), e.at(1).as<std::string>());
            }
            return a.at(3);
        }
        if (type == 2) {
            // 通知は [2, メソッド名, 引数]。ここでは nvim_error_event だけ知らせる
            if (a.at(1).as<std::string>() == "nvim_error_event") {
                std::cerr << "Neovim からのエラー通知: " << a.at(2).as<array>().at(1).as<std::string>()
                          << '\n';
            }
            continue;
        }
        if (type == 0) {
            // Neovim からの要求には答えられないので、失敗として返す（待たせないため）
            std::string reply;
            encode(array{1, a.at(1), std::string("この client は要求を受け付けません"), nullptr},
                   reply);
            conn_->write_all(reply);
        }
    }
}

value client::read_message()
{
    for (;;) {
        std::size_t used = 0;
        if (auto v = try_decode(received_, used)) {
            received_.erase(0, used);
            return std::move(*v);
        }
        conn_->read_some(received_);
    }
}
```

`request()` は、43.4 の形のとおりに `[0, 番号, 名前, 引数]` を作って送り、`read_message()` で 1 つずつメッセージを読みます。

- **自分の番号の応答**：失敗が `nil` でなければ `rpc_error` を投げ、そうでなければ結果を返します。
- **通知**：Neovim は、応答の要らない呼び出しで失敗したときなどに、`nvim_error_event` という通知を送ってきます（Neovim のソースの `serialize_response()`）。これは標準エラーに書き、ほかの通知は読み捨てます。
- **Neovim からの要求**：このクライアントは、Neovim から呼ばれることを考えていません。ただ、答えずにいると、要求した側は応答を待ち続けることになります。そこで、受け付けないという失敗を返します。

`read_message()` は、43.5 の `try_decode()` で値が読めるまで、パイプから読み足します。

### バッファの番号を取り出す

`nvim_create_buf()` の戻り値は ext です。番号を整数で表示したいときのために、`handle_of()` を用意しました。ext の中身のバイト列を、もう一度 `try_decode()` で読んでいます。

### CMake に加える

`CMakeLists.txt` の最後に加えます。

```cmake
# Neovim と msgpack-RPC で話すライブラリと、それを使う道具（第43章）
add_library(nvimrpc
    src/nvimrpc/msgpack.cpp
    src/nvimrpc/client.cpp
)
target_include_directories(nvimrpc PUBLIC include)
if(WIN32)
    target_link_libraries(nvimrpc PRIVATE ws2_32)
endif()

add_executable(nvim_hello tools/nvim_hello.cpp)
target_link_libraries(nvim_hello PRIVATE nvimrpc)

add_executable(textkit_push tools/textkit_push.cpp)
target_link_libraries(textkit_push PRIVATE textkit nvimrpc)

add_executable(nvimrpc_tests tests/msgpack_test.cpp)
target_link_libraries(nvimrpc_tests PRIVATE nvimrpc GTest::gtest_main)
gtest_discover_tests(nvimrpc_tests)
```

Windows では、TCP のために Winsock のライブラリ `ws2_32` をリンクします。`nvimrpc_tests` は、43.5 の読み書きを確かめる GoogleTest のテスト（`tests\msgpack_test.cpp`）です。msgpack の仕様どおりのバイト列になるか、43.4 の `nvim_command` の要求と同じバイト列になるか、`d4 00 03` がバッファ 3 として読めるか、などを確かめています。

## 43.7 nvim_hello で試す

最初のプログラムは、Neovim の版を表示して、Neovim にあいさつを出すだけのものです。`tools\nvim_hello.cpp` を作ります。

```cpp
// 動いている Neovim につないで、版を表示し、Neovim にあいさつを出す（第43章）
// 使い方：nvim_hello <アドレス>
//   アドレスは Neovim で :echo v:servername と打つと分かる
#include <cstdlib>
#include <exception>
#include <iostream>

#include "nvimrpc/client.h"

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8); // 日本語のメッセージを文字化けさせない
#endif
    if (argc < 2) {
        std::cerr << "使い方: nvim_hello <アドレス>\n";
        return 2;
    }

    try {
        nvimrpc::client nvim(argv[1]);

        // [チャネル番号, API の情報] が返る
        const auto info = nvim.request("nvim_get_api_info", {});
        const auto& pair = info.as<nvimrpc::array>();
        const auto channel = pair.at(0).as<std::int64_t>();
        const auto& version = *pair.at(1).find("version");

        std::cout << "チャネル: " << channel << '\n'
                  << "Neovim: " << version.find("major")->as<std::int64_t>() << '.'
                  << version.find("minor")->as<std::int64_t>() << '.'
                  << version.find("patch")->as<std::int64_t>() << '\n'
                  << "API レベル: " << version.find("api_level")->as<std::int64_t>() << '\n';

        // Neovim のメッセージ欄に出す。引数は [[文字列, 強調グループ]...], 履歴に残すか, opts
        nvim.request("nvim_echo",
                     {nvimrpc::array{nvimrpc::array{"C++ からこんにちは", "MoreMsg"}}, true,
                      nvimrpc::map{}});
    } catch (const std::exception& e) {
        std::cerr << "nvim_hello: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
```

`nvim_get_api_info()` は、`[チャネルの番号, API の情報]` を返します（`:help nvim_get_api_info()`）。API の情報はマップで、`version` の中に版の番号と API のレベルが入っています（`:help api-metadata`）。`vim.version()` も、同じ情報から版を作っています。

`nvim_echo()` は、メッセージ欄に文字を出します。1 つ目の引数は `[文字, 強調グループ]` の組の配列、2 つ目はメッセージの履歴に残すかどうか、3 つ目は `opts` です。`opts` は空のマップにしました。

### ビルドして動かす

第42章と同じく、64 ビットの Developer PowerShell で、textkit のフォルダーに移ってビルドします。

```powershell
cmake --build --preset release --target nvimrpc_tests nvim_hello textkit_push
.\build\release\nvimrpc_tests.exe
```

テストがすべて通ったら、Neovim で `:terminal` を開き、その中で動かします。Neovim の中の端末では、`$env:NVIM` に、その Neovim のアドレスが入っています。

```powershell
cd $env:USERPROFILE\src\textkit
.\build\release\nvim_hello.exe $env:NVIM
```

次のように表示され、メッセージ欄に「C++ からこんにちは」と出れば成功です。チャネルの番号は、環境によって違います。

```text
チャネル: 4
Neovim: 0.13.0
API レベル: 15
```

`:messages` で、あいさつが履歴に残っていることも確かめられます。

## 43.8 C++ からバッファへ書き込む

いよいよ、textkit で数えた単語の一覧を、Neovim のバッファに書き込みます。`tools\textkit_push.cpp` を作ります。ファイルの前半には、引数を読む `parse_args()` と、入力の行を `word_counter` に足していく `count_words()` があります（全体はサンプルを見てください）。`--server` を省いたときは、環境変数 `NVIM` のアドレスを使います。ここでは `main()` を見ます。

```cpp
int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        const auto opt = parse_args(argc, argv);
        if (opt.server.empty()) {
            std::cerr << "textkit_push: つなぐ先が分かりません。--server <アドレス> を付けてください\n";
            return 2;
        }

        // 1. 単語を数える
        textkit::word_counter counter;
        if (opt.file) {
            std::ifstream in(*opt.file, std::ios::binary);
            if (!in) {
                std::cerr << "textkit_push: 開けません: " << *opt.file << '\n';
                return 1;
            }
            counter = count_words(in);
        } else {
            counter = count_words(std::cin);
        }

        // 2. バッファに書く行を作る
        nvimrpc::array lines;
        lines.emplace_back("単語の総数：" + std::to_string(counter.total()));
        lines.emplace_back("");
        int rank = 1;
        for (const auto& [word, count] : counter.most_common(opt.n)) {
            lines.emplace_back(std::to_string(rank++) + ". " + word + "（" + std::to_string(count)
                               + " 回）");
        }

        // 3. Neovim につなぎ、スクラッチバッファを作って書き込み、右に開く
        nvimrpc::client nvim(opt.server);
        const nvimrpc::value buf = nvim.request("nvim_create_buf", {false, true});
        nvim.request("nvim_buf_set_lines", {buf, 0, -1, true, std::move(lines)});
        nvim.request("nvim_open_win", {buf, true, nvimrpc::map{{"split", "right"}}});

        std::cout << "バッファ " << nvimrpc::handle_of(buf) << " に書き込みました\n";
    } catch (const nvimrpc::rpc_error& e) {
        std::cerr << "textkit_push: Neovim が失敗を返しました: " << e.what() << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "textkit_push: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
```

`main()` は、3 つの段階に分かれています。

1. ファイルか標準入力を読み、textkit の `word_counter` で単語を数えます。
2. バッファに書く行を、`array` に作ります。API で渡す行には、改行を含めてはいけません（`:help api-lines`）。
3. Neovim につなぎ、API を 3 つ呼びます。

3 つの API は、Lua で書けば次のとおりです。

```lua
local buf = vim.api.nvim_create_buf(false, true)
vim.api.nvim_buf_set_lines(buf, 0, -1, true, lines)
vim.api.nvim_open_win(buf, true, { split = "right" })
```

`nvim_create_buf(false, true)` は、バッファの一覧に出ない（`listed` が `false`）、使い捨ての**スクラッチバッファ**（`scratch` が `true`）を作ります（`:help nvim_create_buf()`）。スクラッチバッファは、閉じるときに保存するかを聞かれません。

`nvim_buf_set_lines(buf, 0, -1, true, lines)` は、0 行目から最後まで（`-1`）を `lines` で置き換えます。`nvim_open_win()` は、`split = "right"` で、今のウィンドウの右にバッファを開きます（`:help nvim_open_win()`）。

C++ の側では、`nvim_create_buf()` が返した ext の `buf` を、そのまま次の 2 つの呼び出しに渡しています。

Neovim の `:terminal` で試します。

```powershell
Get-Content src\word_counter.cpp | .\build\release\textkit_push.exe -n 5
```

右に新しいウィンドウが開き、`単語の総数：` の行と、多い順に 5 つの単語が書き込まれれば成功です。

## 43.9 Neovim のコマンドから動かす

毎回 `:terminal` を開くのは手間なので、第42章の `:TopWords` と同じように、コマンドにします。自分の設定の `lua\my\commands.lua` に加えます。

```lua
-- 今のバッファの単語を textkit_push.exe に数えさせ、結果を右のバッファに書き込ませる（第43章）
-- textkit_push.exe は v:servername のアドレスへ msgpack-RPC でつなぎ直して書き込む
-- 例：:TextkitPush 5
vim.api.nvim_create_user_command("TextkitPush", function(opts)
  local exe = vim.fs.joinpath(vim.env.USERPROFILE, "src", "textkit", "build", "release", "textkit_push.exe")
  if vim.fn.executable(exe) == 0 then
    vim.notify("textkit_push.exe がありません：" .. exe, vim.log.levels.ERROR)
    return
  end
  if vim.v.servername == "" then
    vim.notify("この Neovim は RPC のアドレスを持っていません", vim.log.levels.ERROR)
    return
  end
  local n = tonumber(opts.args ~= "" and opts.args or "10")
  if not n or n < 1 or n % 1 ~= 0 then
    vim.notify("数は 1 以上の整数で指定します", vim.log.levels.ERROR)
    return
  end
  vim.system(
    { exe, "--server", vim.v.servername, "-n", tostring(n) },
    { stdin = vim.api.nvim_buf_get_lines(0, 0, -1, false), text = true },
    function(out)
      -- このコールバックは、Neovim がほかの処理をしている途中に呼ばれることがある
      if out.code ~= 0 then
        vim.schedule(function()
          vim.notify(vim.trim(out.stderr), vim.log.levels.ERROR)
        end)
      end
    end
  )
end, { nargs = "?", desc = "今のバッファの単語を textkit_push.exe で数え、結果を書き込ませる" })
```

`vim.system()` で `textkit_push.exe` を起動し、今のバッファの行を標準入力に渡します（`stdin` に行の配列を渡すと、行ごとに改行を付けて書き込みます）。保存していないバッファでも数えられます。

43.2 で見たとおり、`env` を渡さない `vim.system()` では `NVIM` が入らないので、`--server` で `v:servername` を渡しています。

`textkit_push.exe` は、起動されたあと、パイプで同じ Neovim につなぎ直して書き込みます。コマンドは起動したらすぐに戻り、書き込みは Neovim がふだんの処理の合間に行います。`vim.system()` の 3 つ目の引数は、プログラムが終わったときに呼ばれる関数です。第30章で見たとおり、この関数の中では、そのまま `vim.notify()` を呼ばずに `vim.schedule()` に包みます。

`:restart` して、textkit の `src\word_counter.cpp` を開き、`:TextkitPush 5` を実行します。

## 43.10 FFI と RPC の使い分け

第42章の FFI と、この章の RPC を比べます。

| | LuaJIT の FFI（第42章） | msgpack-RPC（この章） |
|---|---|---|
| 主になる側 | Neovim の Lua が C の関数を呼ぶ | C++ のプログラムが Neovim の API を呼ぶ |
| 動く場所 | Neovim のプロセスの中 | 別のプロセス |
| C++ の側が落ちたとき | Neovim ごと落ちる | C++ のプログラムだけが終わる |
| 1 回の呼び出しの重さ | 関数を呼ぶだけ | バイト列にして、パイプで送って、応答を待つ |
| C++ の側の作り | `extern "C"` の関数と DLL | 普通の実行ファイル。言語も問わない |
| 向いていること | 小さな処理を何度も呼ぶ | C++ の道具の結果を Neovim に見せる。Neovim を外から操作する |

`:TopWords` と `:TextkitPush` は、同じ結果を、逆の向きから作っています。ビルドやテストのように時間のかかる処理を C++ の道具で行い、結果だけを Neovim に送りたいときは、RPC が向いています。

## 43.11 設計メモ

- **msgpack を自分で書く**：Neovim の API で使う型だけに絞り、100 行ほどにした。仕様にある書き方と同じバイト列になることを、テストで確かめる。
- **要求は 1 つずつ**：要求を送ったら、その応答が来るまで次を送らない。速さよりも、43.4 の Neovim の決まりを気にしなくてよいことを選んだ。
- **パイプだけを使う**：TCP の部分も書いたが、この本の手順ではパイプのアドレスだけを使う。
- **読み終えてからつなぐ**：`textkit_push` は、入力をすべて読んで数え終えてから Neovim につなぐ。つないだまま長く待たせない。
- **アドレスは引数で渡す**：`$NVIM` に頼らず、`vim.system()` からは `--server` で渡す。`$NVIM` は、端末から手で動かすときのための代わりにする。

## 43.12 読まないもの

- **msgpack のライブラリ**：msgpack の公式の C++ ライブラリ（msgpack-cxx）などを使えば、読み書きを自分で書かずに済みます。型の数が増えたり、速さが必要になったりしたら、検討します。
- **UI のプロトコル**：GUI のフロントエンドは、`--embed` で Neovim を起動し、`nvim_ui_attach()` で画面の描画を受け取ります（`:help --embed`）。画面を自分で描くための仕組みなので、この本では使いません。
- **バッファの変更の通知**：`nvim_buf_attach()` を呼ぶと、バッファが変わるたびに `nvim_buf_lines_event` という通知が届きます（`:help api-buffer-updates`）。C++ の道具が、編集中のテキストを追いかけたいときに使えます。
- **API の情報から関数を作る**：`nvim --api-info` は、すべての API 関数の名前と引数の型を msgpack で出力します（`:help api-mapping`）。これを読んで、C++ の関数を自動で作るクライアントもあります。
- **信頼しない相手**：`nvim_chan_set()` の `trust` を `false` にすると、そのチャネルから届く API の呼び出しを断れます（0.13 で加わりました）。別のパソコンの Neovim とつなぐときのためのものです。

## 43.13 試す

### nvimrpc を作る

1. textkit に、`include\nvimrpc\` の 2 つのヘッダー、`src\nvimrpc\` の 2 つのソース、`tests\msgpack_test.cpp` を作り、`CMakeLists.txt` に 43.6 の行を加えます。
2. 64 ビットの Developer PowerShell で、`nvimrpc_tests` をビルドして動かし、すべて通ることを確かめます。

### Neovim とつなぐ

1. 43.3 の手順で、Neovim 同士の `--remote-send` と `vim.rpcrequest()` を試します。
2. `tools\nvim_hello.cpp` を作ってビルドし、Neovim の `:terminal` から `.\build\release\nvim_hello.exe $env:NVIM` を動かします。
3. `tools\textkit_push.cpp` を作ってビルドし、43.8 の `Get-Content` の行を試します。
4. 自分の設定に `:TextkitPush` を加えて `:restart` し、`:TextkitPush 5` を実行します。

### Git に記録する

textkit のフォルダーで記録します。

```powershell
git add include/nvimrpc src/nvimrpc tools tests/msgpack_test.cpp CMakeLists.txt
git commit -m "msgpack-RPC のクライアント（nvimrpc）と textkit_push を加える"
```

自分の設定も、同じように記録しておきます。

## 43.14 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `パイプを開けませんでした: …（エラー 2）` と出る | そのアドレスの Neovim が動いていない。`:echo v:servername` でアドレスを確かめる。`$env:NVIM` を使うのは、Neovim の `:terminal` の中だけ |
| `つなぐ先が分かりません` と出る | `--server` を付けず、`NVIM` も入っていない。Neovim の外の PowerShell から動かすときは、`--server` にアドレスを渡す |
| `:TextkitPush` で `textkit_push.exe がありません` と出る | textkit を `release` でビルドしていない。`build\release\textkit_push.exe` があるかを確かめる |
| `Neovim が失敗を返しました: Invalid buffer id` のように出る | 引数の型や順番が違う。`:help` の関数の説明と、`request()` に渡した配列を見比べる |
| Neovim が `input()` の入力などを待っているあいだ、書き込みが起きない | 多くの API 関数は、Neovim がそのような形で入力を待っているあいだは後回しになる（`:help api-fast`）。入力を済ませると処理される |
| 日本語のメッセージが文字化けする | ソースを `/utf-8` でコンパイルしていない（textkit の `CMakeLists.txt` の `add_compile_options(/utf-8)` を消した）か、`SetConsoleOutputCP()` を消した |
| `nvimrpc_tests` で `EncodesRequestLikeNvimDocs` だけ失敗する | 文字列の中の `\xa6` のすぐ後に、`e` のような 16 進数の文字を続けて書いた。C++ では `"\xa6e"` が 1 つの文字になるので、`"\xa6" "echo 1"` のように分ける |
| `--listen` で起動した Neovim に、`--remote-send` が届かない | アドレスの書き間違い。PowerShell では `//./pipe/demo` のように `/` で書くと、引用符が要らない |

## まとめ

- Neovim の API は、Lua からだけでなく、外のプログラムから RPC でも呼べます。リリースされた関数は、Neovim 2.0 まで形が変わりません。
- Neovim は起動するたびに RPC の入り口を開き、アドレスは `v:servername` に入ります。Windows では名前つきパイプです。Neovim の端末で動くプログラムは、`$NVIM` でアドレスを知れます。
- RPC でつないだ相手は何でもできるので、TCP ではなくパイプを使います。
- msgpack-RPC のメッセージは、要求 `[0, 番号, 名前, 引数]`、応答 `[1, 番号, 失敗, 結果]`、通知 `[2, 名前, 引数]` の 3 種類です。バッファなどの番号は ext 型で届きます。
- msgpack の読み書きは、必要な型に絞れば短く書けます。パイプからは途中で切れたバイトが届くので、読み切れないときは続きを待ちます。
- C++ の道具が Neovim に結果を見せたいときは RPC、Neovim が小さな処理を何度も呼びたいときは FFI が向いています。

次の第44章では、この本を振り返り、Neovim の新しい版に付いていく方法を見ます。

## 練習問題

1. `nvim_hello` に、Neovim の今のバッファの名前を表示する処理を加えてください。
2. `textkit_push` で書き込んだバッファの `'filetype'` を `markdown` にしてください。
3. `:TextkitPush` を 2 回実行すると、右のウィンドウが 2 つになります。前の結果のウィンドウがあれば、そこに書き直すようにするには、どうすればよいでしょうか。
4. Neovim を `nvim --listen 127.0.0.1:6666` で起動し、`textkit_push --server 127.0.0.1:6666` で書き込めることを確かめてください。試したら、TCP で待ち受ける Neovim は終わらせます。
5. 43.6 の `request()` が、Neovim からの要求（種類が 0 のメッセージ）を、答えずに読み捨てていたとします。Neovim が `vim.rpcrequest()` でこのプログラムを呼んだとき、何が起きるでしょうか。

（答えの例：1. `nvim.request("nvim_buf_get_name", {0})` の戻り値を `as<std::string>()` で表示する。0 は今のバッファの意味／2. `nvim_buf_set_lines` のあとに `nvim.request("nvim_set_option_value", {"filetype", "markdown", nvimrpc::map{{"buf", buf}}})` を加える。`'filetype'` はバッファのオプションなので、`buf` を opts で渡す（`:help nvim_set_option_value()`）／3. 方法の 1 つは、`nvim_buf_set_name()` で `textkit://top-words` のような名前を付けておくこと。次に書くときは、`nvim_exec_lua()` で `vim.fn.bufnr("textkit://top-words")` を返す Lua を実行し、`-1` でなければそのバッファに `nvim_buf_set_lines()` で書き直す。そのバッファを表示しているウィンドウが無ければ、`nvim_open_win()` で開く／4. `client` は、`:` を含むアドレスを TCP として扱うので、そのまま書き込める。TCP で待ち受けると、同じパソコンのほかのプログラムからもつなげて、API で何でもできてしまう。だから普段はパイプを使う／5. `vim.rpcrequest()` は応答が返るまで待つので、Neovim は応答を待ったまま動かなくなる。`vim.rpcrequest()` の `opts` に `timeout` を渡していれば、その時間で失敗になる（`:help vim.rpcrequest()`））

## 参照した情報源

- `:help api`、`:help api-rpc`、`:help msgpack-rpc`、`:help rpc-connecting`、`:help api-types`、`:help api-lines`、`:help api-indexing`、`:help api-fast`、`:help api-metadata`、`:help api-mapping`、`:help api-contract`、`:help api-buffer-updates`
- `:help nvim_get_api_info()`、`:help nvim_echo()`、`:help nvim_create_buf()`、`:help nvim_buf_set_lines()`、`:help nvim_open_win()`、`:help nvim_exec_lua()`、`:help nvim_chan_set()`
- `:help --listen`、`:help --headless`、`:help --embed`、`:help v:servername`、`:help $NVIM`、`:help serverstart()`、`:help serverlist()`、`:help sockconnect()`、`:help vim.rpcrequest()`、`:help vim.rpcnotify()`、`:help vim.system()`、`:help channel-rpc`、`:help clientserver`、`:help --remote-send`、`:help --remote-expr`、`:help deprecated-0.13`
- Neovim 0.13.0 のソース：`src/nvim/msgpack_rpc/channel.c`（失敗の応答が `[種類, 説明]` であること、`nvim_error_event`）、`src/nvim/api/private/defs.h`（失敗の種類の番号、ext の型の番号の並び）、`src/nvim/msgpack_rpc/unpacker.c`（ext の中身が msgpack の整数であること）、`src/nvim/msgpack_rpc/server.c`（Windows のパイプのアドレスが `//./pipe/` で始まること）、`runtime/lua/vim/_core/system.lua`（`stdin` に配列を渡すと行ごとに改行を付けること）、`CMakeLists.txt`（API のレベルが 15 であること）
- MessagePack-RPC の仕様と MessagePack の仕様（`:help msgpack-rpc` に挙げられているもの）
- nvimrpc は、Linux の g++ と clang++ で警告なくビルドでき、msgpack のテストが通ることを確かめた。Python で書いた、Neovim の応答をまねる小さなサーバー（msgpack の読み書きも別に書いたもの）につなぎ、`nvim_hello` と `textkit_push` が要求を正しく送り、ext のバッファの番号をそのまま送り返し、途中で切れた応答と、間に挟まった通知を正しく扱うことを確かめた。本物の Neovim との接続と、Windows の MSVC でのビルド、名前つきパイプでの接続は未確認
