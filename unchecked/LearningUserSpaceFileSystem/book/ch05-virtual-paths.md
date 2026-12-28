# 第5章　仮想パスの正規化とハッシュ

## この章で作るもの

前章までは、ホストOSのファイルを`std::filesystem::path`で指定していました。ここからは、OSに左右されない、ゲームの中だけの名前を使います。

この章で作る`VPath`は、次のことを引き受けます。

- いろいろな書き方を、1つの形にそろえる
- どれか1つの環境で使えない名前を、開発中に見つける
- 検索に使う数値（ハッシュ）を、できればコンパイル時に計算しておく

## 問題：同じ文字列が、OSによって別の意味になる

`std::filesystem::path`は移植性のある標準機能です。それでも、同じ文字列を渡した結果は環境によって変わります。`code/ch05/examples/path_surprises.cpp`で確かめました。

```powershell
.\out\msvc\examples\Release\path-surprises.exe
```

Windowsの結果：

| input | parts | absolute | normalized |
|---|---:|---|---|
| `ui/title.png` | 2 | false | `ui/title.png` |
| `ui\title.png` | 2 | false | `ui/title.png` |
| `/ui/title.png` | 3 | false | `/ui/title.png` |
| `C:/ui/title.png` | 4 | true | `C:/ui/title.png` |
| `ui/../../title.png` | 4 | false | `../title.png` |

`Hero.png`を`hero.png`として開けたか：true

Linux（WSL2）の結果：

| input | parts | absolute | normalized |
|---|---:|---|---|
| `ui/title.png` | 2 | false | `ui/title.png` |
| `ui\title.png` | 1 | false | `ui\title.png` |
| `/ui/title.png` | 3 | true | `/ui/title.png` |
| `C:/ui/title.png` | 3 | false | `C:/ui/title.png` |
| `ui/../../title.png` | 4 | false | `../title.png` |

`Hero.png`を`hero.png`として開けたか：false

`parts`は、パスがいくつの部分に分かれたかです。違いが3つ見つかります。

1. `ui\title.png`は、Windowsでは2つに分かれ、Linuxでは`\`を含む**1個のファイル名**になります
2. `C:/ui/title.png`は、Windowsでは絶対パス、Linuxでは`C:`という名前のディレクトリです
3. `Hero.png`を`hero.png`として開くと、Windowsでは成功し、Linuxでは失敗します

3番目は特に厄介です。Windowsで開発している間は何の問題も起きず、ほかの環境に持っていったときに初めて「ファイルがない」と言われます。

`std::filesystem::path`が悪いのではありません。この型の仕事は、**そのOSの**パスを正しく扱うことだからです。私たちに必要なのは、どのOSでも同じ意味になる、別の名前です。

## 考え方1：仮想パスの規則

**仮想パス（virtual path）**は、本書のファイルシステムの中だけで通じる名前です。規則を先に決めてしまいます。

| 項目 | 規則 |
|---|---|
| 文字コード | UTF-8 |
| 区切り | `/`だけ |
| 起点 | 常に仮想的な根。先頭に`/`は付けない |
| 大文字と小文字 | 区別する |
| 根の表し方 | 空の文字列 |

同じファイルを指す書き方は、1つにそろえます。これを**正規化（normalization）**と呼びます。

| 入力 | 正規化した結果 | 理由 |
|---|---|---|
| `ui//./title.png` | `ui/title.png` | 空の部分と`.`は意味を持たない |
| `ui/old/../title.png` | `ui/title.png` | `..`は1つ戻る |
| `ui/` | `ui` | 末尾の`/`は区別しない |
| `ui/../../x` | エラー | 根より上はない |
| `/ui/title.png` | エラー | ホストの絶対パスを渡した間違いの可能性が高い |

次に、受け付けない名前を決めます。考え方は「**どれか1つの環境で困る名前は、どの環境でも断る**」です。Linuxで作ったデータがWindowsで展開できない、という事故を、作った時点で見つけられます。

| 断るもの | 例 | 理由 |
|---|---|---|
| 記号 `\ : * ? " < > \|` と制御文字 | `C:/x`、`a?` | Windowsで使えない |
| 末尾の`.`と空白 | `end.` | Windowsのシェルが対応していない |
| 装置の名前 | `NUL`、`nul.txt`、`COM1` | Windowsでは、拡張子が付いてもファイルではなく装置を指す |
| 不正なUTF-8 | `FF`というバイト | 文字として解釈できない |
| 結合文字 | か＋濁点 | 次で説明する |
| 長すぎる名前 | 256バイト以上 | 多くのファイルシステムの上限に合わせる |

### 見た目が同じ、別の文字列

「が」という文字には、Unicodeで2通りの表し方があります。

| 形 | 文字の並び | UTF-8のバイト列 |
|---|---|---|
| NFC（合成した形） | が（U+304C） | `E3 81 8C` |
| NFD（分解した形） | か（U+304B）＋ 濁点（U+3099） | `E3 81 8B E3 82 99` |

画面では同じに見えても、バイト列が違うので、別のファイル名として扱われます。macOSで作ったファイル名には、NFDのものが混ざることがあります。

正式な対処は、どちらかの形に変換することです。ただし、それには数千文字分の変換表が必要です。本書では表を持たず、分解した形に現れる**結合文字が含まれていたら断る**ことにします。対象は次の範囲です。

- U+0300〜036F（アクセント記号など）
- U+3099、U+309A（濁点と半濁点）
- U+1100〜11FF（ハングルの字母）

この方法は、UnicodeのNFCの判定としては不完全です。ここに挙げた範囲の外にも、正規化で変わる文字はあります。逆に、合成した形がなく、結合文字を使うしかない文字は、正しいのに断られます。アセットの名前に使う文字は開発チームが決められるので、この制限で実用になると判断しました。利用者が自由に名前を付けるファイルを扱うなら、UnicodeのデータからNFCに変換するほうが勝ちます。

## 考え方2：名前の代わりに数値で探す

規則がそろったので、同じファイルは必ず同じ文字列になります。次は検索です。

`characters/enemy_01/textures/body_albedo.dds`のような長い文字列を、読み込みのたびに比べるのは無駄です。そこで、文字列から64ビットの数値を計算し、以後はその数値だけで探します。この計算を**ハッシュ（hash）**と呼びます。

ハッシュには、違う文字列が偶然同じ数値になる**衝突（collision）**があります。どれくらい心配すべきでしょうか。ファイル数を*n*とすると、どこかで衝突が起こる確率は、およそ *n*² ÷ 2⁶⁵ です。

| ファイル数 | 衝突の確率（おおよそ） |
|---:|---:|
| 1万 | 3,700億分の1 |
| 10万 | 37億分の1 |
| 100万 | 3,700万分の1 |

めったに起こりませんが、0ではありません。しかし、この問題には都合のよい性質があります。**出荷するファイルの名前は、作成時に全部分かっている**のです。アーカイブを作るときに衝突を調べ、もしあれば名前を1つ変えてもらえば済みます。実行時に文字列を比べ直す必要はありません。

存在しない名前のハッシュが、偶然、存在するファイルと一致することはありえます。その場合は、間違ったファイルが開きます。確率は、100万個のファイルに対して1回の検索につき約18兆分の1です。本書はこれを受け入れます。

計算方法には、公開された仕様があり、短く書けて速い**XXH64**を使います。誰かがわざと衝突を作ろうとする場面では、このハッシュは役に立ちません。その話は付録Gで扱います。

## 実装

`code/ch05`は、前章の完成状態に次のファイルを加えたものです。

| 追加したファイル | 内容 |
|---|---|
| `include/hako/hash.hpp` | XXH64 |
| `include/hako/vpath.hpp`、`src/vpath.cpp` | 仮想パス |
| `tests/hash_test.cpp`、`vpath_test.cpp`、`compile_fail/` | テスト |
| `examples/path_surprises.cpp` | 冒頭の実験 |
| `bench/path_cost.*` | 費用の測定 |

### 段階1：コンパイル時にも動くハッシュ

`code/ch05/include/hako/hash.hpp`：

```cpp
#pragma once
// XXH64。パスの検索に使う速いハッシュ。改ざんの検出には使えない。
#include "hako/config.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace hako {

namespace detail {

template <class T>
constexpr T load_little(const char* p) {
    if consteval {
        T value = 0; // コンパイル時はmemcpyを使えないので、1バイトずつ組み立てる
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            value |= static_cast<T>(static_cast<unsigned char>(p[i])) << (8 * i);
        }
        return value;
    } else {
        T value;
        std::memcpy(&value, p, sizeof(T));
        return value;
    }
}

} // namespace detail

constexpr std::uint64_t xxh64(std::string_view input, std::uint64_t seed = 0) {
    constexpr std::uint64_t p1 = 0x9E3779B185EBCA87;
    constexpr std::uint64_t p2 = 0xC2B2AE3D27D4EB4F;
    constexpr std::uint64_t p3 = 0x165667B19E3779F9;
    constexpr std::uint64_t p4 = 0x85EBCA77C2B2AE63;
    constexpr std::uint64_t p5 = 0x27D4EB2F165667C5;
    const auto round = [=](std::uint64_t acc, std::uint64_t lane) {
        return std::rotl(acc + lane * p2, 31) * p1;
    };

    const char* p = input.data();
    std::size_t left = input.size();
    std::uint64_t h = 0;
    if (left >= 32) {
        std::uint64_t acc[4] = {seed + p1 + p2, seed + p2, seed, seed - p1};
        for (; left >= 32; left -= 32, p += 32) {
            for (int i = 0; i < 4; ++i) {
                acc[i] = round(acc[i], detail::load_little<std::uint64_t>(p + 8 * i));
            }
        }
        h = std::rotl(acc[0], 1) + std::rotl(acc[1], 7) + std::rotl(acc[2], 12) +
            std::rotl(acc[3], 18);
        for (const std::uint64_t a : acc) {
            h = (h ^ round(0, a)) * p1 + p4;
        }
    } else {
        h = seed + p5;
    }
    h += input.size();
    for (; left >= 8; left -= 8, p += 8) {
        h = std::rotl(h ^ round(0, detail::load_little<std::uint64_t>(p)), 27) * p1 + p4;
    }
    if (left >= 4) {
        h = std::rotl(h ^ (detail::load_little<std::uint32_t>(p) * p1), 23) * p2 + p3;
        left -= 4;
        p += 4;
    }
    for (; left > 0; --left, ++p) {
        h = std::rotl(h ^ (static_cast<unsigned char>(*p) * p5), 11) * p1;
    }
    h = (h ^ (h >> 33)) * p2;
    h = (h ^ (h >> 29)) * p3;
    return h ^ (h >> 32);
}

} // namespace hako
```

計算の流れは仕様のとおりです。32バイトずつ4本に分けて混ぜ、残りを8、4、1バイトずつ加え、最後に全体をかき混ぜます。

注目してほしいのは`load_little`の`if consteval`です。C++23の機能で、**コンパイル時に計算しているかどうか**で処理を分けます。実行時には`std::memcpy`でまとめて読むのが速いのですが、`std::memcpy`はコンパイル時の計算では使えません。そこで、コンパイル時だけ1バイトずつ組み立てます。

2つの道があるなら、結果が同じことを確かめなければなりません。

`code/ch05/tests/hash_test.cpp`（抜粋）：

```cpp
HAKO_TEST("xxh64 gives the same value at compile time and at run time") {
    // 45文字。32バイト単位、8バイト、4バイト、1バイトの処理をすべて通る
    constexpr std::string_view text = "0123456789abcdefghijklmnopqrstuvwxyz/ABCDEFGH";
    static_assert(text.size() == 45);
    constexpr std::uint64_t at_compile_time = hako::xxh64(text);
    const std::string copy(text);
    CHECK_EQ(hako::xxh64(copy), at_compile_time);
}
```

45文字という半端な長さは、32、8、4、1バイトの処理をすべて通るように選びました。

### 段階2：名前の検査

`vpath.hpp`から、名前を1個調べる関数を見ます。

`code/ch05/include/hako/vpath.hpp`（抜粋）：

```cpp
// 区切りを含まない1個の名前を調べる。問題がなければ nullopt
constexpr std::optional<PathError> check_name(std::string_view name) {
    if (name.size() > 255) {
        return PathError{PathIssue::too_long, 255};
    }
    for (std::size_t i = 0; i < name.size();) {
        const std::size_t at = i;
        const std::optional<char32_t> c = decode_utf8(name, i);
        if (!c) {
            return PathError{PathIssue::invalid_utf8, at};
        }
        if (*c < 0x20 || *c == 0x7F ||
            (*c < 0x80 && std::string_view("\\:*?\"<>|").contains(static_cast<char>(*c)))) {
            return PathError{PathIssue::forbidden_character, at};
        }
        const bool combining = (*c >= 0x0300 && *c <= 0x036F) || *c == 0x3099 || *c == 0x309A ||
                               (*c >= 0x1100 && *c <= 0x11FF);
        if (combining) {
            return PathError{PathIssue::decomposed, at};
        }
    }
    if (name.ends_with('.') || name.ends_with(' ')) {
        return PathError{PathIssue::trailing, name.size() - 1};
    }
    if (is_reserved_name(name)) {
        return PathError{PathIssue::reserved, 0};
    }
    return std::nullopt;
}
```

UTF-8を1文字ずつ読む`decode_utf8`と、装置の名前かどうかを調べる`is_reserved_name`は、同じ[vpath.hpp](../code/ch05/include/hako/vpath.hpp)にあります。`decode_utf8`は、必要以上に長いバイト列で書かれた文字も断ります。例えば`C0 AF`は、規則を無視して読めば`/`になるバイト列です。これを認めると、区切りの検査をすり抜けられてしまいます。

問題が見つかったときは、種類だけでなく位置も返します。

`code/ch05/include/hako/vpath.hpp`（抜粋）：

```cpp
struct PathError {
    PathIssue issue;
    std::size_t position; // 元の文字列の先頭からのバイト数
};
```

前章で「理由は`enum`だけで足りる」と決めましたが、ここでは事情が違います。このエラーを受け取るのは主に作成ツールで、最後に読むのは人間です。「12バイト目に使えない文字があります」と言えるほうが、直す時間を短くできます。

### 段階3：正規化

`code/ch05/include/hako/vpath.hpp`（抜粋）：

```cpp
// 正規化済みの仮想パス。根は空文字列
class VPath {
public:
    VPath() = default;

    // 正規化して作る。文字列を確保するので、読み込み経路では使わない
    static std::expected<VPath, PathError> parse(std::string_view text);

    std::string_view view() const { return text_; }
    PathId id() const { return path_id(text_); }
    friend auto operator<=>(const VPath&, const VPath&) = default;

private:
    std::string text_;
};
```

`VPath`を外から作る方法は、空の根を除けば`parse`だけです。そのため、**`VPath`を受け取った関数は、中身が必ず正規化されていると信じてよい**ことになります。検査は入口の1回で済みます。

`code/ch05/src/vpath.cpp`（抜粋）：

```cpp
std::expected<VPath, PathError> VPath::parse(std::string_view text) {
    if (text.starts_with('/')) {
        return std::unexpected(PathError{PathIssue::absolute, 0});
    }
    VPath path;
    for (std::size_t begin = 0; begin < text.size();) {
        const std::size_t end = std::min(text.find('/', begin), text.size());
        const std::string_view name = text.substr(begin, end - begin);
        if (name == "..") {
            if (path.text_.empty()) {
                return std::unexpected(PathError{PathIssue::escapes_root, begin});
            }
            const std::size_t slash = path.text_.rfind('/');
            path.text_.resize(slash == std::string::npos ? 0 : slash);
        } else if (!name.empty() && name != ".") {
            if (const auto error = detail::check_name(name)) {
                return std::unexpected(PathError{error->issue, begin + error->position});
            }
            if (!path.text_.empty()) {
                path.text_ += '/';
            }
            path.text_ += name;
            if (path.text_.size() > 65535) {
                return std::unexpected(PathError{PathIssue::too_long, begin});
            }
        }
        begin = end + 1;
    }
    return path;
}
```

`/`で区切りながら、結果を後ろに足していきます。`..`が来たら、最後の`/`から後ろを削ります。結果が空のときに`..`が来たら、根より上に出ようとしているのでエラーです。

### 段階4：コンパイル時のパス

プログラムに直接書くパスは、コンパイル時にハッシュまで計算できます。

`code/ch05/include/hako/vpath.hpp`（抜粋）：

```cpp
// "ui/title.png"_vp はコンパイル時にハッシュになる。正規化されていなければコンパイルエラー
consteval PathId operator""_vp(const char* text, std::size_t size) {
    const std::string_view path(text, size);
    if (!is_normalized(path)) {
        throw "the path literal is not normalized"; // 定数式の中なので、実行時には投げられない
    }
    return path_id(path);
}
```

`consteval`を付けた関数は、必ずコンパイル時に計算されます。その途中で`throw`に行き着くと、計算が成り立たないのでコンパイルエラーになります。実行時に例外が飛ぶことはありません。

`"ui//title.png"_vp`と書くと、MSVCは次のエラーを出しました。

```text
path_literal.cpp(10,23): error C2131: 式は定数に評価されませんでした
```

「間違ったコードがコンパイルできないこと」もテストします。CMakeのテストから、失敗するはずのファイルをビルドします。

`code/ch05/tests/compile_fail/path_literal.cpp`：

```cpp
// GOODを定義するとコンパイルでき、定義しないとコンパイルエラーになることを確かめる。
#include "hako/vpath.hpp"

using namespace hako::literals;

int main() {
#ifdef GOOD
    constexpr auto id = "ui/title.png"_vp;
#else
    constexpr auto id = "ui//title.png"_vp;
#endif
    return id.value == 0;
}
```

`GOOD`を定義した正しいほうもビルドし、成功することを確かめています。そうしないと、ヘッダーの名前を間違えたような無関係な理由で失敗していても、「期待どおり失敗した」と見えてしまうからです。

### 段階5：同居できない組を見つける

最後に、作成ツールのための検査です。

`code/ch05/src/vpath.cpp`（抜粋）：

```cpp
std::optional<PathConflict> find_conflict(std::span<const VPath> paths,
                                          PathId (*hash)(std::string_view)) {
    std::map<std::string, std::size_t> folded;
    std::map<PathId, std::size_t> ids;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        std::string key(paths[i].view());
        std::ranges::transform(key, key.begin(), detail::ascii_upper);
        if (const auto [same, added] = folded.try_emplace(std::move(key), i); !added) {
            const auto kind = paths[same->second] == paths[i]
                                  ? PathConflict::Kind::duplicate
                                  : PathConflict::Kind::differs_in_case_only;
            return PathConflict{kind, same->second, i};
        }
        const PathId id = hash ? hash(paths[i].view()) : paths[i].id();
        if (const auto [same, added] = ids.try_emplace(id, i); !added) {
            return PathConflict{PathConflict::Kind::hash_collision, same->second, i};
        }
    }
    return std::nullopt;
}
```

見つけるのは3種類です。同じパス、大文字と小文字だけが違うパス、ハッシュが衝突するパス。

仮想パスは大文字と小文字を区別しますが、`ui/Hero.png`と`ui/hero.png`の同居は認めません。Windowsでは両方をばらファイルとして置けないためです。なお、大文字と小文字をそろえるのは英字だけです。`É`と`é`のような文字には対応していません。

本物の衝突は簡単には作れないので、引数`hash`で計算方法を差し替えられるようにしました。テストでは、長さをそのまま返す弱いハッシュを渡して、検出できることを確かめています。

`code/ch05/tests/vpath_test.cpp`（抜粋）：

```cpp
HAKO_TEST("vpath: finds paths that cannot live in one archive") {
    const auto make = [](std::initializer_list<std::string_view> texts) {
        std::vector<VPath> paths;
        for (const auto text : texts) {
            paths.push_back(VPath::parse(text).value());
        }
        return paths;
    };
    CHECK(!hako::find_conflict(make({"a", "b", "a/b"})));

    const auto duplicate = hako::find_conflict(make({"a", "b", "./a"}));
    REQUIRE(duplicate);
    CHECK(duplicate->kind == PathConflict::Kind::duplicate);
    CHECK_EQ(duplicate->second, std::size_t{2});

    const auto by_case = hako::find_conflict(make({"ui/Hero.png", "ui/hero.png"}));
    REQUIRE(by_case);
    CHECK(by_case->kind == PathConflict::Kind::differs_in_case_only);

    // XXH64で衝突する組は簡単には作れないので、長さだけを返すハッシュで確かめる
    const auto weak = [](std::string_view s) { return hako::PathId{s.size()}; };
    const auto collision = hako::find_conflict(make({"abc", "xyz"}), weak);
    REQUIRE(collision);
    CHECK(collision->kind == PathConflict::Kind::hash_collision);
}
```

## テスト

断るべき入力については、種類と位置の両方を確かめます。

`code/ch05/tests/vpath_test.cpp`（抜粋）：

```cpp
HAKO_TEST("vpath: rejects names that Windows cannot store") {
    expect_issue("C:/x", PathIssue::forbidden_character, 1);
    expect_issue("ui\\title.png", PathIssue::forbidden_character, 2);
    expect_issue("a/b?", PathIssue::forbidden_character, 3);
    expect_issue(std::string_view("a\0b", 3), PathIssue::forbidden_character, 1);
    expect_issue("a/end.", PathIssue::trailing, 5);
    expect_issue("a/end /b", PathIssue::trailing, 5);
    expect_issue("a/NUL", PathIssue::reserved, 2);
    expect_issue("a/nul.txt", PathIssue::reserved, 2);
    expect_issue("com1", PathIssue::reserved, 0);
    expect_issue("LPT\xC2\xB2", PathIssue::reserved, 0);
    expect_text("console/com10/null", "console/com10/null");
}
```

最後の行は、断って**はいけない**名前です。`console`は`CON`で始まり、`com10`は`COM1`に似ていますが、どちらも普通の名前です。検査を厳しくしすぎる間違いは、こうして確かめないと気づけません。

`code/ch05`で、第2章と同じコマンドを実行します。

```text
Test project .../code/ch05/out/msvc
 1/10 Test  #1: unit .............................   Passed    0.02 sec
 2/10 Test  #2: selftest_reports_failure .........   Passed    0.01 sec
 3/10 Test  #3: selftest_rejects_empty_run .......   Passed    0.01 sec
 4/10 Test  #4: portability ......................   Passed    0.03 sec
 5/10 Test  #5: portability_detects_violation ....   Passed    0.02 sec
 6/10 Test  #6: path_literal_GOOD ................   Passed    0.50 sec
 7/10 Test  #7: path_literal_BAD .................   Passed    0.96 sec
 8/10 Test  #8: bench_smoke ......................   Passed    0.59 sec
 9/10 Test  #9: bench_error_cost .................   Passed    0.47 sec
10/10 Test #10: bench_path_cost ..................   Passed    0.18 sec

100% tests passed out of 10

Total Test time (real) =   2.81 sec
```

## 費用を測る

パスを数値にするまでの費用を、段階ごとに比べます。約45文字のパス64種類を使いました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe path-cost
```

| 処理 | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| `filesystem::path`を作って正規化 | 245 ns | 231 ns |
| `VPath::parse`とハッシュ | 337 ns | 227 ns |
| ハッシュだけ | 6.2 ns | 6.0 ns |
| 計算済みの値を使う | 0.2 ns | 0.3 ns |

環境は第3章と同じで、15回の中央値です。

自作の`parse`は、標準ライブラリより速くありません。Windowsではむしろ遅いという結果です。文字を1つずつ検査し、文字列を組み立てているので、不思議ではありません。

大事なのは、上の2行と下の2行の差です。正規化は、ハッシュの計算の約40〜55倍かかります。だから、**正規化は作成ツールや起動時に済ませ、ゲームの実行中は計算済みの`PathId`だけを使います**。遅い処理を速くするより、実行中に行わないほうが効果的です。

## 設計を振り返る

**大文字と小文字を区別しない設計もあります。** すべて小文字にそろえてからハッシュを計算すれば、書き間違いに強くなります。Windowsだけで開発し、外部のツールが勝手に大文字を混ぜてくるなら、そのほうが勝つでしょう。本書が区別するのは、間違いを吸収するよりも、早く見つけて直すほうがよいと考えたためです。

**`VPath`はホストのパスに変換できません。** 変換が必要なのは、ばらファイルを扱う`HostDirFs`だけなので、第8章でその中に閉じ込めます。どこからでも変換できるようにすると、仮想パスとホストのパスが混ざる元の問題に戻ってしまいます。

残っている制約です。

- `PathId`から元の名前には戻せません。「見つからない」という記録に数値しか残らないと、調べるのに苦労します。名前を引き当てる方法は、第24章のツールで用意します
- Unicodeの正規化は、上で述べたとおり簡略化したものです

## 演習

1. **確認**：次の入力を`VPath::parse`に渡すと、どうなるでしょうか。先に予想してから、テストを書いて確かめてください。`a/./b/..`、`...`、`a/..b`、`aux.c`、`a /b`
2. **改造**：ディレクトリを表す`VPath`と相対パスから、新しい`VPath`を作る`join`を書いてください。`models/enemy`と`../shared/body.dds`からは、`models/shared/body.dds`ができます。
3. **設計**：開発の途中で、アセットの名前を一斉に変えることになりました。プログラムには古い名前の`_vp`リテラルが残っています。見逃さずに見つける仕組みを考えてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Microsoft Learn：ファイル、パス、名前空間の名前付け](https://learn.microsoft.com/en-us/windows/win32/fileio/naming-a-file)
- [Unicode標準附属書 #15：正規化形式](https://unicode.org/reports/tr15/)
- [xxHashの仕様](https://github.com/Cyan4973/xxHash/blob/dev/doc/xxhash_spec.md)
- [cppreference：consteval](https://en.cppreference.com/w/cpp/language/consteval)
