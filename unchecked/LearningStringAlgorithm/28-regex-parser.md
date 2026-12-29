# 第28章 構文解析

第6部では、正規表現エンジンを作ります。**正規表現**は、文字列の「形」を書くための、短い記法です。

- `\d\d\d-\d\d\d\d`：数字3つ、ハイフン、数字4つ
- `colou?r`：`color`と`colour`の両方
- `(Sun|Mon)day`：`Sunday`か`Monday`

ここまでの章のパターンは、文字を並べただけのものでした。正規表現では、`?`や`|`が**意味**を持ちます。`ab*`の`*`は、`b`だけにかかるのでしょうか。それとも、`ab`全体にかかるのでしょうか。

検索する前に、パターンの**構造**を読み取る必要があります。この章では、パターンを木に変えます。検索は、次の章からです。

章を終えると、次のことができるようになります。

- 文法を書き、演算子の優先順位を文法で表せる
- 文法の1行を1つの関数にして、構文木を作れる
- 書き間違いの位置を、利用者に伝えられる

## 28.1 扱う記法

| 記法 | 意味 |
|---|---|
| `a` | その文字 |
| `.` | 改行`\n`以外の、どの1バイトでも |
| `[abc]`、`[a-z]`、`[^a]` | 集合に含まれる1バイト。`^`で始まれば、含まれない1バイト |
| `\d`、`\w`、`\s` | 数字、語の文字（英数字と`_`）、空白 |
| `\*`など | 記号そのもの |
| `ab` | `a`の後に`b` |
| `a\|b` | `a`か`b` |
| `a*`、`a+`、`a?` | 0回以上、1回以上、0回か1回 |
| `(ab)` | まとまり |
| `^`、`$` | テキストの先頭、末尾 |

よく使われる正規表現には、ほかにも`{2,4}`（回数の指定）や`\1`（前に一致した内容）などがあります。回数の指定は練習問題4で、`\1`を外した理由は次の章で説明します。

1文字は**1バイト**です。日本語の`あ`は3バイトなので、`あ+`は「最後の1バイトだけの繰り返し」になってしまいます。`(あ)+`と書けば、まとまりとして繰り返せます。`.`も1バイトに一致します。

## 28.2 文法を書く

まず、正しいパターンの書き方を、規則にします。`{ }`は0回以上の繰り返し、`[ ]`は省略できること、`" "`は文字そのものを表します。

```
選択     = 連結 { "|" 連結 }
連結     = { 繰り返し }
繰り返し = 要素 [ "*" | "+" | "?" ]
要素     = "(" 選択 ")" | "[" 集合 "]" | "\" 文字 | "." | "^" | "$" | 文字
```

この規則の集まりを**文法**と呼びます。

優先順位は、文法の**深さ**に表れています。`*`は「要素」のすぐ後にしか付かないので、`ab*`の`*`は`b`だけにかかります。全体にかけたいときは、`(ab)*`のように、括弧で1つの要素にします。`|`は一番外側なので、最も弱く結び付きます。`a|bc`は、「`a`」か「`bc`」です。

## 28.3 構文木

文法のとおりに読み取った構造を、木で表します。これを**構文木**と呼びます。`a|b*c`は、次のようになります。

```mermaid
graph TD
    r["alternate（選択）"] --> a["a"]
    r --> c["concat（連結）"]
    c --> s["star（0回以上）"]
    c --> x["c"]
    s --> b["b"]
```

葉には、1文字ではなく**文字の集合**を持たせます。`a`は要素が1つの集合、`.`は255個の集合です。こうすれば、後の処理では1種類の葉だけを考えれば済みます。集合には、第10章で使った`std::bitset`を使います。

`include/stralgo/regex_ast.hpp`

<!-- file: include/stralgo/regex_ast.hpp -->
```cpp
enum class Kind {
    empty,      // 空文字列
    bytes,      // 集合に含まれる1バイト
    begin,      // ^ テキストの先頭
    end,        // $ テキストの末尾
    concat,     // 子を順に並べたもの
    alternate,  // 子のどれか1つ
    star,       // 子の0回以上の繰り返し
    plus,       // 子の1回以上の繰り返し
    optional,   // 子が0回か1回
};
```

<!-- file: include/stralgo/regex_ast.hpp -->
```cpp
// 構文木のノード。
struct Node {
    Kind kind = Kind::empty;
    ByteSet set;
    std::vector<Node> children;
};
```

`std::vector<Node>`を、`Node`自身のメンバーにできるのは、C++17からです。`vector`は、要素の型がまだ完成していなくても宣言できます。

## 28.4 文法の1行を、1つの関数にする

文法の規則ごとに関数を作り、文法に別の規則が出てきたら、その関数を呼びます。括弧の中には、また「選択」が現れるので、関数は回り回って自分自身を呼びます。この作り方を**再帰下降構文解析**と呼びます。

`include/stralgo/regex_parser.hpp`

「選択」の関数です。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    // 選択 = 連結 { "|" 連結 }
    Parsed parse_alternate() {
        Node result{Kind::alternate, {}, {}};
        do {
            Parsed child = parse_concat();
            if (!child) {
                return child;
            }
            result.children.push_back(*std::move(child));
        } while (accept('|'));
        return simplify(std::move(result));
    }
```

「連結」は、`|`、`)`、または終わりが来るまで、繰り返しを集めます。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    // 連結 = { 繰り返し }
    Parsed parse_concat() {
        Node result{Kind::concat, {}, {}};
        while (!at_end() && peek() != '|' && peek() != ')') {
            Parsed child = parse_repeat();
            if (!child) {
                return child;
            }
            result.children.push_back(*std::move(child));
        }
        return simplify(std::move(result));
    }
```

「繰り返し」は、要素を1つ読み、記号があれば包みます。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    // 繰り返し = 要素 [ "*" | "+" | "?" ]
    Parsed parse_repeat() {
        if (is_repeat()) {
            return fail("繰り返す対象がない");
        }
        Parsed atom = parse_atom();
        if (!atom || !is_repeat()) {
            return atom;
        }
        const char mark = next();
        const Kind kind = mark == '*'   ? Kind::star
                          : mark == '+' ? Kind::plus
                                        : Kind::optional;
        return Node{kind, {}, {*std::move(atom)}};
    }
```

「要素」は、最初の1文字を見れば、どの形かが決まります。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    // 要素 = "(" 選択 ")" | "[" 集合 "]" | "\" 文字 | "." | "^" | "$" | 文字
    Parsed parse_atom() {
        const char c = next();
        switch (c) {
            case '(':
                return parse_group();
            case '[':
                return parse_set();
            case '\\':
                if (at_end()) {
                    return fail("「\\」の後に文字がない");
                }
                return make_bytes(escape(next()));
            case '.':
                return make_bytes(~byte_range('\n', '\n'));
            case '^':
                return Node{Kind::begin, {}, {}};
            case '$':
                return Node{Kind::end, {}, {}};
            default:
                return make_bytes(byte_range(c, c));
        }
    }
```

どの関数も、**次の1文字を見るだけ**で進み方を決めています。戻ってやり直すことはないので、手間はパターンの長さに比例します。

### 失敗を値で返す

戻り値の`Parsed`は、`std::expected<Node, ParseError>`の別名です。`std::expected`はC++23で加わった型で［1］、**成功した値か、失敗の理由か**のどちらか一方を持ちます。`if (child)`で成功したかを調べ、`*child`で値を、`child.error()`で理由を取り出します。失敗は、`std::unexpected`で包んで返します。

`std::optional`でも失敗は表せますが、理由を持てません。利用者の書き間違いは珍しいことではないので、例外ではなく、普通の戻り値として扱います。

## 28.5 手で追う

`a|b*c`を読む様子です。

| 位置 | 見ている文字 | すること |
|---|---|---|
| 0 | `a` | 選択 → 連結 → 繰り返し → 要素。`a`の葉を作る |
| 1 | `\|` | 繰り返しの記号ではない。連結も終わる。選択が`\|`を読み、次の連結へ |
| 2 | `b` | 繰り返し → 要素。`b`の葉を作る |
| 3 | `*` | 繰り返しが読み、`b`を`star`で包む |
| 4 | `c` | 連結が続く。`c`の葉を作る |
| 5 | （終わり） | 連結は`star`と`c`の2つ。選択は`a`と連結の2つ |

子が1つしかない連結や選択は、`simplify`で子そのものに置き換えます。`a`だけのパターンが、選択の中の連結の中の`a`にならないようにするためです。

## 28.6 角括弧の中

角括弧の中では、`*`や`.`は普通の文字です。代わりに、別の規則があります。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    // 集合 = [ "^" ] { 文字 [ "-" 文字 ] | "\" 文字 }
    Parsed parse_set() {
        const bool negated = accept('^');
        ByteSet set;
        // 最初の「]」は、普通の文字として扱う。
        for (bool first = true; first || at_end() || peek() != ']'; first = false) {
            if (at_end()) {
                return fail("「[」が閉じていない");
            }
            const char c = next();
            if (c == '\\' && !at_end()) {
                set |= escape(next());
            } else if (pattern_.size() - at_ >= 2 && peek() == '-' &&
                       pattern_[at_ + 1] != ']') {
                next();
                const char last = next();
                if (to_index(c) > to_index(last)) {
                    return fail("範囲の順序が逆になっている");
                }
                set |= byte_range(c, last);
            } else {
                set |= byte_range(c, c);
            }
        }
        next();
        return make_bytes(negated ? ~set : set);
    }
```

間違えやすいのは、次の3つです。

- `[]a]`の最初の`]`は、普通の文字
- `[c-]`の最後の`-`は、普通の文字
- `[z-a]`は、順序が逆なので誤り。バイトの比較は、第4章で見たとおり、`unsigned char`に直して行う

## 28.7 誤りの位置を伝える

`ParseError`には、気づいた位置が入ります。`a**`なら位置2、`(ab`なら終わりの位置3です。次のように表示できます。

```
a**
  ^ 繰り返す対象がない
```

`a**`の誤りは、「連結」が次の繰り返しを読もうとしたときに、対象のない`*`として見つかります。最初に書いたコードには、「繰り返しの直後の記号」を調べる専用の確認もありました。しかし、それを消しても、位置もテストの結果も変わらなかったので、残していません。

もう1つ、確かめるべき誤りがあります。**入れ子の深さ**です。`((((…`と100万個の括弧を並べると、関数の呼び出しも100万段になり、スタックがあふれて異常終了します。利用者が書いたパターンを受け取るプログラムでは、攻撃に使われます。

<!-- file: include/stralgo/regex_parser.hpp -->
```cpp
    Parsed parse_group() {
        // 関数の呼び出しが深くなりすぎないように、入れ子を制限する。
        if (++depth_ > max_depth) {
            return fail("括弧の入れ子が深すぎる");
        }
        Parsed node = parse_alternate();
        if (node && !accept(')')) {
            return fail("「(」が閉じていない");
        }
        --depth_;
        return node;
    }
```

上限は50段にしました。最初は200段にしていましたが、AddressSanitizerを付けた構成で、`stack-overflow`が報告されました。この構成は、1回の呼び出しに多くのスタックを使うからです。どこまで耐えられるかは、構成やスタックの大きさで変わります。余裕を持って決めます。

## 28.8 テストする

構文木を`(concat a (star b))`のような文字列にして、比べます。木の形を、目で確かめやすくなります。

`tests/regex_parser_test.cpp`

<!-- file: tests/regex_parser_test.cpp -->
```cpp
INSTANTIATE_TEST_SUITE_P(
    Trees, RegexParserTest,
    ::testing::Values(
        ParseCase{"", "(empty)"}, ParseCase{"a", "a"}, ParseCase{"ab", "(concat a b)"},
        ParseCase{"ab*", "(concat a (star b))"},
        ParseCase{"(ab)*", "(star (concat a b))"},
        ParseCase{"a|bc", "(alternate a (concat b c))"},
        ParseCase{"a|b|c", "(alternate a b c)"},
        ParseCase{"a|", "(alternate a (empty))"},
        ParseCase{"(a|b)+c?", "(concat (plus (alternate a b)) (optional c))"},
        ParseCase{"^a$", "(concat (begin) a (end))"}, ParseCase{"[a-c]", "[abc]"},
        ParseCase{"[c-]", "[-c]"}, ParseCase{"[]a]", "[]a]"}, ParseCase{"[a^]", "[^a]"},
        ParseCase{"[\\]x]", "[]x]"}, ParseCase{"\\*", "*"},
        ParseCase{"\\d", "[0123456789]"}, ParseCase{"[+\\d]", "[+0123456789]"}));```

`TEST_P`は、同じ確認を、値を変えて繰り返すためのGoogleTestの機能です。値ごとに別のテストとして数えられるので、どれが失敗したかがすぐに分かります。

誤りの例も同じように並べ、位置を確かめます。さらに、記号をでたらめに並べた2万個のパターンを与え、範囲外の読み取りが起きないことを、AddressSanitizerで確かめます。

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| 繰り返しの記号を読まない | 構文木の形が違う |
| 最後まで読んだかを確かめない | `ab)c`の誤りを見逃す |
| `[]a]`の最初の`]`を特別扱いしない | 形と誤りの両方が違う |
| `[c-]`の最後の`-`を特別扱いしない | 形が違う |
| 範囲の順序を`char`の符号で判断する | `[z-a]`の誤りを見逃す |
| 括弧を抜けても、深さを戻さない | 並んだ括弧を誤って断る |
| `\`の後に文字があるかを確かめない | ASanが範囲外の読み取りを報告した |

この章では、計測を行いません。パターンは短く、読み取るのは最初の1回だけだからです。

## 28.9 いつ使うのか

再帰下降構文解析は、正規表現だけのものではありません。数式、設定ファイル、検索条件の`(A または B) かつ C`のように、入れ子になる記法なら、同じ作り方が使えます。

使わないほうがよいのは、次のような場面です。

- JSONのような、広く使われている形式。実績のあるライブラリを使うほうが安全
- 区切り文字で分けるだけの、単純な形式。`std::views::split`で足りる

標準ライブラリの`std::regex`は、コンストラクターで構文解析をします。誤りがあれば、`std::regex_error`を投げます。`code()`で種類は分かりますが、位置は分かりません。

## まとめ

- 文法を先に書く。優先順位は、規則の深さで表せる
- 規則1つを関数1つにすると、文法とコードを見比べられる
- 失敗は`std::expected`で、位置と理由を付けて返す
- 入れ子の深さには、上限を付ける

次の第29章では、この構文木を使って検索します。最も素直な方法は、たった25文字のテキストで行き詰まります。

## 練習問題

1. **（手で追う）** `(a|b)+c?`の構文木を書いてください。
2. **（手で追う）** `a|`、`()`、`a|*`、`[a`のうち、正しいパターンはどれですか。誤りなら、報告される位置も答えてください。
3. **（コードを変える）** `\D`を「数字以外」にするには、どこを変えればよいでしょうか。
4. **（コードを変える）** 「`x`を`m`回以上`n`回以下繰り返す」という構文木を、いまある種類のノードだけで作る関数を書いてください。

解答例は[巻末](answers.md#第28章-構文解析)にあります。

## 参考文献

1. ISO/IEC. "Programming languages — C++" 作業草案、`std::expected`。<https://eel.is/c++draft/expected>
