# 第2章 GoogleTestで文字列処理をテストする

次の検索関数には、バグがあります。

`tests/support/skipping_search.hpp`

<!-- file: tests/support/skipping_search.hpp -->
```cpp
// 間違い：不一致のとき、一致した文字数だけまとめて進む。
inline std::vector<std::size_t> find_all_skipping(std::string_view text,
                                                  std::string_view pattern) {
    std::vector<std::size_t> positions;
    std::size_t start = 0;
    while (start + pattern.size() <= text.size()) {
        std::size_t matched = 0;
        while (matched < pattern.size() && text[start + matched] == pattern[matched]) {
            ++matched;
        }
        if (matched == pattern.size()) {
            positions.push_back(start);
            ++start;
        } else {
            start += std::max<std::size_t>(matched, 1);
        }
    }
    return positions;
}
```

「3文字一致したなら、その3文字は調べ終わったのだから、3つ先へ進めばよい」。もっともらしい考えです。思いつく例を試すと、すべて正しく動きます。

<!-- file: tests/oracle_test.cpp -->
```cpp
TEST(SkippingBug, PassesFamiliarExamples) {
    EXPECT_EQ(find_all_skipping("hello world", "world"), (Positions{6}));
    EXPECT_EQ(find_all_skipping("hello world", "o"), (Positions{4, 7}));
    EXPECT_EQ(find_all_skipping("hello world", "cat"), Positions{});
    EXPECT_EQ(find_all_skipping("banana", "ana"), (Positions{1, 3}));
}
```

しかし、`"aaab"`から`"aab"`を探すと、位置1にあるのに見つけられません。

例を手で選ぶとき、私たちは、自分が思いつく場面しか選べません。バグは、思いつかなかった場面に残ります。では、**思いつかない入力を、どうやって試せばよいのでしょうか**。

この章では、別の方法で求めた正解と比べることで、入力選びを機械に任せます。章を終えると、次のことができるようになります。

- 境界値を、思いつきではなく手順で洗い出せる
- 1つのテストを、複数のアルゴリズムに適用できる
- 総当たりと乱数で、手書きの例をすり抜けるバグを見つけられる

## 2.1 関数の約束を決める

テストの前に、「正しい」とは何かを決めます。この本の検索関数は、どれも次の約束を守ります。

- **テキスト（text）**に現れる**パターン（pattern）**の開始位置を、昇順ですべて返す
- 位置は、文字数ではなくバイト数で数える
- 重なる一致も返す。`"aaaa"`の中の`"aa"`は、位置0、1、2にある
- パターンが空なら、0からテキストの長さまでのすべての位置を返す

最後の項目は、不思議に見えるかもしれません。空の文字列は、どの位置にも「0文字の一致」として現れると考えます。長さ3のテキストなら、文字の間と両端で、答えは4か所です。

約束どおりに素直に書いた検索が、次の`naive::find_all`です。すべての開始位置で、先頭から1文字ずつ比べます。

`include/stralgo/naive.hpp`

<!-- file: include/stralgo/naive.hpp -->
```cpp
    std::vector<std::size_t> positions;
    if (pattern.size() > text.size()) {
        return positions;
    }
    for (std::size_t start = 0; start <= text.size() - pattern.size(); ++start) {
        std::size_t matched = 0;
        while (matched < pattern.size() && text[start + matched] == pattern[matched]) {
            ++matched;
        }
        if (matched == pattern.size()) {
            positions.push_back(start);
        }
    }
    return positions;
```

引数の型`std::string_view`は、文字列をコピーせずに参照する型です。詳しくは第4章で扱います。

## 2.2 境界値を洗い出す

プログラムの振る舞いが切り替わる境目の入力を、**境界値（boundary value）**と呼びます。間違いは境目に集まりやすいので、優先して試します。

検索では、次の順に考えると漏れが減ります。

| 見るもの | 境目 | 試す入力 |
|---|---|---|
| テキストの長さ | 0 | 空のテキスト |
| パターンの長さ | 0 | 空のパターン |
| 2つの長さの関係 | 等しい、逆転する | 全体が一致、パターンのほうが長い |
| 一致の位置 | 先頭、末尾 | 先頭だけ、末尾だけ、両方 |
| 一致どうしの関係 | 重なる | `"aaaa"`と`"aa"` |
| 文字の値 | 0、0x80以上 | `'\0'`を含む入力、日本語 |

コードにすると、次のようになります。

`tests/search_contract_test.cpp`

<!-- file: tests/search_contract_test.cpp -->
```cpp
TEST_P(SearchContract, EmptyInputs) {
    const auto find_all = GetParam().find_all;
    EXPECT_EQ(find_all("", ""), (Positions{0}));
    EXPECT_EQ(find_all("abc", ""), (Positions{0, 1, 2, 3}));
    EXPECT_EQ(find_all("", "a"), Positions{});
}

TEST_P(SearchContract, PatternLongerThanText) {
    EXPECT_EQ(GetParam().find_all("ab", "abc"), Positions{});
}

TEST_P(SearchContract, WholeTextAndBothEnds) {
    const auto find_all = GetParam().find_all;
    EXPECT_EQ(find_all("abc", "abc"), (Positions{0}));
    EXPECT_EQ(find_all("abcxx", "abc"), (Positions{0}));
    EXPECT_EQ(find_all("xxabc", "abc"), (Positions{2}));
    EXPECT_EQ(find_all("abcxabc", "abc"), (Positions{0, 4}));
}
```

`Positions`は`std::vector<std::size_t>`の短い名前です。`(Positions{0, 4})`を丸かっこで囲むのは、`EXPECT_EQ`がマクロだからです。囲まないと、波かっこの中のコンマが、引数の区切りとして扱われます。

`TEST_P`と`GetParam()`は、2.3節で説明します。

### `'\0'`を含む文字列の書き方

C++の文字列は、途中に`'\0'`を含められます。ところが、`"a\0b"`をそのまま`std::string_view`に渡すと、最初の`'\0'`で終わりだと解釈され、`"a"`になってしまいます。

末尾に`sv`を付けると、長さも一緒に渡されます。

<!-- file: tests/search_contract_test.cpp -->
```cpp
    EXPECT_EQ(find_all("a\0b\0b"sv, "\0b"sv), (Positions{1, 3}));
```

`sv`を使うために、ファイルの先頭のほうで`using namespace std::string_view_literals;`と書いています。

### 1行の確認を消すと、何が起きるか

`naive::find_all`の最初の`if`は、余分に見えるかもしれません。パターンのほうが長ければ、ループが1回もまわらずに終わりそうだからです。

`if`を消し、テキストが`"ab"`、パターンが`"abc"`のテストを動かしました。

| 構成 | 結果 |
|---|---|
| `debug`、`asan` | `Assertion failed: string_view subscript out of range`と表示して停止 |
| `release` | メモリーの不正アクセス（`0xc0000005`）で失敗 |

`text.size() - pattern.size()`は、2 - 3です。`std::size_t`は負の数を表せないので、結果は-1ではなく、18446744073709551615という巨大な数になります。そのためループが始まり、テキストの外まで読んでしまいました。

このように、短い側の境界値は、符号なし整数の引き算の間違いをよく見つけます。

## 2.3 1つのテストを、すべてのアルゴリズムに使う

この本では、検索だけで10種類近いアルゴリズムを作ります。テストを毎回コピーすると、手間がかかるうえ、一部だけ直し忘れるかもしれません。

GoogleTestの**値パラメーター化テスト（value-parameterized test）**を使うと、テストの中身と、試す対象を分けられます。

まず、対象を表す型と、テストの土台になるクラスを用意します。

`tests/support/search_contract.hpp`

<!-- file: tests/support/search_contract.hpp -->
```cpp
struct SearchAlgorithm {
    std::string name;
    std::vector<std::size_t> (*find_all)(std::string_view text,
                                         std::string_view pattern);
};

inline void PrintTo(const SearchAlgorithm& algorithm, std::ostream* out) {
    *out << algorithm.name;
}

// 検索アルゴリズムに共通のテスト。中身はsearch_contract_test.cppにある。
// 各アルゴリズムのテストファイルで、INSTANTIATE_TEST_SUITE_Pを使って適用する。
class SearchContract : public ::testing::TestWithParam<SearchAlgorithm> {};
```

- `find_all`は、検索関数を指すポインターです。約束がそろっているので、どのアルゴリズムも同じ型で扱えます
- `PrintTo`は、テストが失敗したときの表示方法を決めます。これがないと、アルゴリズムの名前が分かりません［1］

`TEST_P`で書いたテストは、それだけでは実行されません。各アルゴリズムのファイルで、対象を渡します。

`tests/naive_test.cpp`

<!-- file: tests/naive_test.cpp -->
```cpp
INSTANTIATE_TEST_SUITE_P(Naive, SearchContract,
                         ::testing::Values(SearchAlgorithm{"naive", &naive::find_all}));
```

テストの中で`GetParam()`を呼ぶと、渡した`SearchAlgorithm`が返ります。

新しいアルゴリズムを作ったら、この数行を書くだけで、同じテストがすべて適用されます。

## 2.4 正解役と突き合わせる

境界値のテストは、章の冒頭のバグを見つけられるでしょうか。共通テストを`find_all_skipping`に適用してみました。

結果は、**境界値のテスト5件がすべて成功**でした。空の入力も、両端の一致も、重なる一致も、正しく処理します。このバグが現れるには、「途中まで一致して失敗し、しかも飛ばした部分から正しい一致が始まる」という、込み入った条件が必要だからです。

### バグを手で追う

いちばん短い失敗例の1つ、テキスト`bbba`とパターン`bba`で追います。正解は位置1です。

| `start` | 比べること | `matched` | 次の動き |
|---:|---|---:|---|
| 0 | `b`=`b` ○、`b`=`b` ○、`b`と`a` × | 2 | 2つ進む |
| 2 | 残り2文字で、パターンより短い | – | 終わり |

```
位置       0 1 2 3
テキスト   b b b a
           b b a        start = 0
             b b a      正解。start = 1は飛ばされた
```

一致した2文字の中から、次の一致が始まっていました。調べ終わったのは「位置0から始まる一致」だけで、「位置1から始まる一致」ではなかったのです。どれだけ進んでよいかを正しく求める方法は、第6章のKMP法で学びます。

### 正解を別の方法で求める

こうした入力を人が思いつく必要はありません。入力をたくさん作り、答えが正しいかを機械に判定させます。

そのためには、正解を教えてくれるものが必要です。これを**正解役（テストオラクル、test oracle）**と呼びます。この本の検索では、次の関数を使います。

`tests/support/reference_search.hpp`

<!-- file: tests/support/reference_search.hpp -->
```cpp
// 正解役。すべての開始位置で、部分文字列を切り出して比べる。
inline std::vector<std::size_t> expected_positions(std::string_view text,
                                                   std::string_view pattern) {
    std::vector<std::size_t> positions;
    for (std::size_t start = 0; start + pattern.size() <= text.size(); ++start) {
        if (text.substr(start, pattern.size()) == pattern) {
            positions.push_back(start);
        }
    }
    return positions;
}
```

正解役に速さは要りません。大切なのは次の2つです。

- **見ただけで正しいと納得できること。** 「各位置から同じ長さを切り出し、等しければ加える」は、約束の文章とほぼ同じです
- **テストする実装と独立していること。** 同じ考え方で書くと、同じ間違いをします。文字ごとの比較は標準ライブラリに任せ、`naive`とも共有しません

正解役も間違える可能性があります。だから、答えを手で決めた2.2節のテストも残します。`naive`が境界値のテストに通り、正解役とも一致するなら、両方が同じように間違っている可能性は小さくなります。

## 2.5 小さな入力をすべて試す

入力を作る1つ目の方法は、**総当たり**です。`a`と`b`だけの文字列なら、長さ`n`のものは2の`n`乗通りしかありません。0から始まる番号の各ビットを、`a`か`b`に対応させて作ります。

<!-- file: tests/support/binary_text.hpp -->
```cpp
// 0から2^length - 1までの番号を、文字aとbだけの文字列に1対1で対応させる。
inline std::string binary_text(std::size_t length, std::size_t code) {
    std::string text(length, 'a');
    for (std::size_t i = 0; i < length; ++i) {
        if ((code >> i) & 1) {
            text[i] = 'b';
        }
    }
    return text;
}
```

長さ8以下のテキスト511通りと、長さ5以下のパターン63通りを組み合わせ、32,193通りをすべて試します。

<!-- file: tests/search_contract_test.cpp -->
```cpp
TEST_P(SearchContract, AllShortBinaryStrings) {
    const auto find_all = GetParam().find_all;
    for (std::size_t n = 0; n <= 8; ++n) {
        for (std::size_t m = 0; m <= 5; ++m) {
            for (std::size_t t = 0; t < (std::size_t{1} << n); ++t) {
                for (std::size_t p = 0; p < (std::size_t{1} << m); ++p) {
                    const std::string text = binary_text(n, t);
                    const std::string pattern = binary_text(m, p);
                    ASSERT_EQ(find_all(text, pattern),
                              expected_positions(text, pattern))
                        << "text=\"" << text << "\" pattern=\"" << pattern << '"';
                }
            }
        }
    }
}
```

新しいことが2つあります。

**`EXPECT_EQ`ではなく`ASSERT_EQ`を使う。** `EXPECT_EQ`は、失敗しても続きを実行します。`ASSERT_EQ`は、失敗したらその関数をすぐに終えます［2］。1か所の間違いで何千件も失敗が並ぶと読めないので、最初の1件で止めます。

**`<<`で入力を表示する。** 入力は機械が作ったので、表示しなければ、何が失敗したのか分かりません。

`find_all_skipping`に適用すると、今度は失敗しました。

```
search_contract_test.cpp(63): error: Expected equality of these values:
  find_all(text, pattern)
    Which is: {}
  expected_positions(text, pattern)
    Which is: { 1 }
text="bbba" pattern="bba"
```

総当たりは短いものから順に試すので、最初に見つかる失敗例のテキストは、最も短いものになります。先ほど手で追えたのは、入力が短かったからです。長さ4のテキストなら、原因を探すのも楽です。

## 2.6 大きな入力を乱数で試す

総当たりは、長さを1増やすたびに入力が2倍になり、長い入力には使えません。長い入力や、ほかの文字は、乱数で作ります。

`tests/support/random_text.hpp`

<!-- file: tests/support/random_text.hpp -->
```cpp
// alphabetの文字だけを使った、長さlengthの文字列を作る。
inline std::string random_text(std::mt19937& engine, std::size_t length,
                               std::string_view alphabet) {
    std::string text(length, '\0');
    for (char& c : text) {
        c = alphabet[engine() % alphabet.size()];
    }
    return text;
}
```

`std::mt19937`は、標準ライブラリの乱数生成器です。最初に渡す数を**シード（seed）**と呼び、同じシードからは、必ず同じ乱数の列が得られます。

テストでは、シードを固定します。実行のたびに入力が変わると、失敗を再現できず、直ったかどうかも確かめられないからです。

<!-- file: tests/search_contract_test.cpp -->
```cpp
            ASSERT_EQ(find_all(text, pattern), expected_positions(text, pattern))
                << "seed=" << seed << " trial=" << trial
                << " text=" << ::testing::PrintToString(text)
                << " pattern=" << ::testing::PrintToString(pattern);
```

`PrintToString`は、`'\0'`や0x80以上のバイトも読める形にして表示します。

### 文字の種類は、少ないほうがよい

乱数なら、何でもよいわけではありません。`find_all_skipping`に、長さ60以下のテキストと長さ10以下のパターンを3000組ずつ与え、バグが現れた組を数えました。

| 使う文字 | 正解に一致がある組 | バグが現れた組 |
|---|---:|---:|
| `a`、`b` | 1488 | 163 |
| `a`、`b`、`c` | 1042 | 23 |
| `a`から`z` | 462 | **0** |

26種類の文字では、3000回試しても1回も見つかりませんでした。このバグが現れるには、2文字以上一致してから失敗することが必要です。ランダムな英小文字の列では、その場面がめったに現れません。

文字を2種類に絞ると、一致、惜しい不一致、繰り返しが頻繁に起きます。検索アルゴリズムのバグは、そうした場所に隠れています。

共通テストでは、2種類、3種類のほかに、`'\0'`、0x7F、0x80、0xFFの4種類だけを使う入力も試します。`char`を負の数として扱う間違いを見つけるためです（第4章）。

この表の数は、`tests/oracle_test.cpp`のテストで確かめています。

## 2.7 テストを動かす

ふだんは、第1章と同じく`ctest --preset debug`と`ctest --preset asan`で全部を動かします。

1つのアルゴリズムだけを調べたいときは、名前で絞ります。

```powershell
ctest --preset debug -R Naive
```

`-R`の後ろは正規表現です。一部だけ動かすのは開発中に限り、書き終えたら必ず全部を動かしてください。共通の部品を変えると、別のアルゴリズムが壊れることがあるからです。

## 2.8 どのテストを、いつ使うのか

| 方法 | 得意なこと | 苦手なこと |
|---|---|---|
| 手で選んだ例 | 約束を読み手に伝える。正解役の間違いに気づける | 思いつかない場面 |
| 総当たり | 小さな範囲に漏れがない。失敗例が短い | 長い入力、文字の種類が多い入力 |
| 乱数 | 長い入力、多様な文字 | 条件が込み入ったバグは、偶然に頼る |

3つは補い合うので、この本ではすべて使います。

正解役との突き合わせが向かない場面もあります。

- **正解を独立に求められない。** 正解役が、テストする実装の写しになってしまうなら、意味がありません。逆向きの操作で元に戻るか、などの性質を確かめるほうが適しています（練習問題3）
- **約束が決まっていない。** 正解役が決めた振る舞いが、いつの間にか仕様になってしまいます
- **速さを確かめたい。** `find_all_skipping`が正しく直っても、速いとは限りません。それには計測が必要です

テストが全部通っても、バグがないことの証明にはなりません。総当たりが保証するのは、試した範囲だけです。だからこの本では、テストに加えて、なぜ正しいのかも言葉で説明します。

## まとめ

- 先に約束を決め、境目になる入力を順に洗い出す
- 手で選んだ例は、思いつかなかったバグを見つけられない
- 単純で独立した正解役があれば、入力選びを機械に任せられる
- 文字の種類を絞った短い入力は、検索のバグを見つけやすい

これで、正しさを確かめる道具がそろいました。次の第3章では、速さを確かめる道具、Google Benchmarkを使います。速さの計測にも、もっともらしい間違いが潜んでいます。

## 練習問題

1. **（手で追う）** `find_all_skipping`で、テキスト`abababb`からパターン`ababb`を探す動きを、2.4節と同じ表にしてください。正解とも比べてください。
2. **（コードを変える）** 一致した後、パターンの長さだけ進む検索を書いてください。共通テストのうち、どれが失敗するでしょうか。先に予想してから確かめてください。
3. **（コードを変える）** テキストとパターンを両方とも逆順にしても、一致の数は変わりません。位置はどう対応するでしょうか。正解役を使わず、この性質だけで`naive::find_all`を確かめるテストを書いてください。
4. **（計測して考える）** 2.6節の実験で、パターンを乱数で作る代わりに、テキストから切り出すと、必ず一致が含まれます。26種類の文字でも、バグをよく見つけられるようになるでしょうか。予想してから数えてください。

解答例は[巻末](answers.md#第2章-googletestで文字列処理をテストする)にあります。

## 参考文献

1. GoogleTest 1.18.0. "Advanced GoogleTest Topics". <https://github.com/google/googletest/blob/v1.18.0/docs/advanced.md>
2. GoogleTest 1.18.0. "GoogleTest Primer". <https://github.com/google/googletest/blob/v1.18.0/docs/primer.md>
