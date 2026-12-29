# 第21章 SA-IS

前章の誘導ソートは、LMSの接尾辞の順序が分かっていれば、残りをすべて並べてくれました。残る問題は、LMSの接尾辞をどう並べるかです。

LMSは、多くても文字数の半分しかありません。S型でLMSになるには、1つ前がL型でなければならず、LMSが2つ続くことはないからです。それでも、そのまま比べると、長い共通部分を何度も読むことになります。

この章では、LMSの接尾辞を並べる問題を、**半分以下の長さの、同じ問題**に縮めます。縮めた問題も、同じ関数で解けます。

章を終えると、次のことができるようになります。

- LMS部分文字列に名前を付け、短い列を作れる
- 再帰が必要な場合と、要らない場合を見分けられる
- 全体の手間が、テキストの長さに比例する理由を説明できる

## 21.1 テキストを短く書き直す

`mississippi`のLMSは、位置1、4、7でした。LMSから次のLMSまでを、両端を含めて切り出します。これを**LMS部分文字列**と呼びます。最後のLMSからは、テキストの末尾までです。

| LMSの位置 | LMS部分文字列 |
|---|---|
| 1 | `issi` |
| 4 | `issi` |
| 7 | `ippi` |

これらを小さい順に並べ、0から番号を付けます。同じ部分文字列には、同じ番号を付けます。この番号を**名前**と呼びます。

| 順番 | LMSの位置 | LMS部分文字列 | 名前 |
|---|---|---|---|
| 0 | 7 | `ippi`（末尾） | 0 |
| 1 | 1 | `issi` | 1 |
| 2 | 4 | `issi` | 1 |

名前を、**テキストに現れる順**に並べると、`[1, 1, 0]`になります。11文字のテキストが、3つの番号の列になりました。

ここで大事なのは、次の性質です。

> LMSの接尾辞どうしの順序は、短い列の接尾辞どうしの順序と同じになる。

短い列の1つの番号が、テキストのひとまとまりを表すからです。先頭の番号が違えば、その部分文字列の大小で順序が決まります。同じなら、次の番号、つまり次のLMS部分文字列を比べます。

短い列`[1, 1, 0]`の接尾辞配列は`[2, 1, 0]`です。0番目、1番目、2番目を、LMSの位置1、4、7に戻すと、`[7, 4, 1]`になります。前章で「分かっているもの」として使った順序が、求められました。

## 21.2 名前を付ける順序も、誘導ソートで

LMS部分文字列を小さい順に並べる方法が、まだ残っています。実は、前章の`induce`に、**LMSを正しくない順のまま**渡すだけで済みます。

テキストに現れる順`[1, 4, 7]`で渡すと、結果は次のようになります。

```
10  7  1  4  0  9  8  3  6  2  5
```

ここからLMSの位置だけを左から拾うと、`[7, 1, 4]`です。LMS部分文字列の順に並んでいます。

なぜでしょうか。手順2と手順3は、LMSから出発し、1文字ずつ前へさかのぼりながら置いていきます。次のLMSに着くまでの文字は、置くときのバケットの選び方に、すべて反映されます。出発点の順序が正しくなくても、**そこから次のLMSまでの文字による順序は正しい**のです。間違っているのは、同じLMS部分文字列どうしの順序だけです。

## 21.3 同じ名前があるとき

すべての名前が違えば、LMS部分文字列の順序が、そのままLMSの接尾辞の順序です。もう並べる必要はありません。

同じ名前があるときだけ、短い列の接尾辞配列が必要です。それを求める関数は、**いま作っているこの関数**です。自分自身を呼び出します。

```
11文字のテキスト → 3つの番号の列 → 接尾辞配列 → LMSの順序 → 誘導ソート
```

短い列は、毎回半分以下になります。`n`文字の手間が`cn`なら、全体は次のとおりです。

```
cn + cn/2 + cn/4 + … < 2cn
```

全体の手間は`O(n)`です。これが、Nongたちが2009年に発表した**SA-IS**です［1］。2011年の論文［2］に、詳しい説明があります。

## 21.4 コード

`include/stralgo/sa_is.hpp`

まず、2つのLMS部分文字列が同じかを調べます。

<!-- file: include/stralgo/sa_is.hpp -->
```cpp
// 位置aとbから始まるLMS部分文字列が、同じかどうかを返す。
inline bool same_lms_substring(Symbols text, const std::vector<bool>& is_s,
                               std::size_t a, std::size_t b) {
    for (std::size_t k = 0;; ++k) {
        // 末尾まで届くLMS部分文字列は1つしかないので、同じになることはない。
        if (a + k == text.size() || b + k == text.size()) {
            return false;
        }
        if (text[a + k] != text[b + k] || is_s[a + k] != is_s[b + k]) {
            return false;
        }
        if (k > 0 && induced_sort::is_lms(is_s, a + k)) {
            return true;
        }
    }
}
```

文字だけでなく、型も比べます。`bcb`と`bcba…`のように、先頭の文字が同じでも、LMS部分文字列が終わる場所が違うことがあるからです。

全体は、5つの段階です。

<!-- file: include/stralgo/sa_is.hpp -->
```cpp
// textの各要素は、kinds未満であること。
inline Positions build(Symbols text, std::size_t kinds) {
    const std::vector<bool> is_s = induced_sort::classify(text);
    const Positions lms = induced_sort::lms_positions(is_s);

    // 1. LMSを仮の順で置いて誘導ソートすると、LMS部分文字列の順に並ぶ。
    const Positions rough = induced_sort::induce(text, kinds, is_s, lms);
    Positions by_substring;
    for (const std::uint32_t i : rough) {
        if (induced_sort::is_lms(is_s, i)) {
            by_substring.push_back(i);
        }
    }

    // 2. 小さいものから名前（番号）を付ける。同じ部分文字列には、同じ名前を付ける。
    std::vector<std::uint32_t> name_at(text.size());
    std::uint32_t names = 0;
    for (std::size_t k = 0; k < by_substring.size(); ++k) {
        if (k > 0 &&
            !same_lms_substring(text, is_s, by_substring[k - 1], by_substring[k])) {
            ++names;
        }
        name_at[by_substring[k]] = names;
    }

    // 3. 名前をテキストの順に並べた、短い列を作る。
    std::vector<std::uint32_t> reduced;
    for (const std::uint32_t i : lms) {
        reduced.push_back(name_at[i]);
    }

    // 4. 同じ名前があれば、短い列の接尾辞配列を求めて、LMSの順序を決める。
    Positions sorted_lms = by_substring;
    if (!lms.empty() && names + 1 < lms.size()) {
        const Positions order = build(reduced, names + 1);
        for (std::size_t k = 0; k < order.size(); ++k) {
            sorted_lms[k] = lms[order[k]];
        }
    }

    // 5. 正しく並んだLMSから、もう一度誘導ソートする。
    return induced_sort::induce(text, kinds, is_s, sorted_lms);
}
```

`reduced`の番号は、`names + 1`種類です。文字ではなく番号の列を扱えるように、前章で`uint32_t`の列にしておいたのは、このためでした。

最後に、文字列から呼ぶための関数です。

<!-- file: include/stralgo/sa_is.hpp -->
```cpp
// 接尾辞配列を、文字数に比例する時間で作る。
inline Positions build(std::string_view text) {
    if (text.size() >= induced_sort::empty) {
        throw std::length_error("text is too long for 32-bit positions");
    }
    return build(induced_sort::to_symbols(text), 256);
}
```

## 21.5 テストする

正解役は、第18章のそのまま並べる方法です。ランダムな文字列に加えて、**フィボナッチ文字列**を使います。`b`と`a`から始めて、前の2つをつなげて次を作る文字列です。`a`、`ab`、`aba`、`abaab`と続き、同じ部分が何重にも現れるので、再帰が深くなります。

コードを6通りに壊しました。

| 壊し方 | 結果 |
|---|---|
| 同じ名前があっても、再帰しない | 見つけた |
| 部分文字列の終わりを見つけられない | 見つけた |
| 短い列の順序を、別の順序の表で戻す | 見つけた |
| 1文字目だけで、同じ名前を付ける | 見つけた |
| 型を比べない | 最初のテストでは**見つからなかった** |
| 末尾まで届いたら、同じとみなす | 最初のテストでは**見つからなかった** |

最後の2つでは、違う部分文字列に同じ名前が付くことがあります。それでも、作った接尾辞配列は、試した入力ではすべて正しくなりました。短い列で、次の番号を比べたときに正しい順序が決まるからです。害は、要らない再帰が増えることだけです。

そこで、`same_lms_substring`を直接確かめるテストを加えました。今は、6通りとも見つかります。

`tests/sa_is_test.cpp`

<!-- file: tests/sa_is_test.cpp -->
```cpp
// 間違えても接尾辞配列は正しくなり、再帰が増えるだけなので、直接確かめる。
TEST(SaIs, ComparesLmsSubstrings) {
    const auto text = induced_sort::to_symbols("cbcbcbcbacbc");
    const auto is_s = induced_sort::classify(text);
    ASSERT_EQ(induced_sort::lms_positions(is_s), (Positions{1, 3, 5, 8, 10}));
    EXPECT_TRUE(sa_is::same_lms_substring(text, is_s, 1, 3));    // bcbとbcb
    EXPECT_FALSE(sa_is::same_lms_substring(text, is_s, 1, 5));   // bcbとbcba
    EXPECT_FALSE(sa_is::same_lms_substring(text, is_s, 3, 10));  // bcbと末尾のbc
}
```

## 21.6 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[21-sa-is.json](../bench/results/21-sa-is.json)にあります。

第18章の2つの方法も、一緒に測り直しました。単位はミリ秒です。

<!-- bench: 21-sa-is.json ms suffix_build/{c}/{r} english/1048576,japanese/1048576,dna/1048576,random4/1048576,english/65536,random4/65536,periodic_miss/16384,periodic_miss/65536 naive,doubling,sa_is -->
| テキスト | そのまま並べる | ダブリング | SA-IS |
|---|---|---|---|
| 英文、1 MiB | 325（0.5%） | 395（2.2%） | 29.7（7.3%） |
| 日本語文、1 MiB | 331（0.8%） | 433（1.2%） | 30.1（6.4%） |
| DNA、1 MiB | 252（0.9%） | 365（1.4%） | 46.4（3.7%） |
| 4種類のランダム、1 MiB | 245（0.6%） | 241（1.0%） | 45.4（5.2%） |
| 英文、64 KiB | 14.0（1.1%） | 14.7（1.5%） | 1.75（1.4%） |
| 4種類のランダム、64 KiB | 11.8（2.7%） | 9.83（3.2%） | 2.65（4.8%） |
| `a`だけ、16 KiB | 30.8（1.2%） | 1.26（2.0%） | 0.240（8.4%） |
| `a`だけ、64 KiB | 604（7.1%） | 5.60（2.4%） | 0.947（9.1%） |

**事実。**

- SA-ISは、どのテキストでも最も速く、ダブリングの約4倍から約14倍の速さだった
- そのまま並べる方法と比べても、1 MiBのテキストで約5倍から約11倍速かった
- `a`だけのテキストを4倍に長くすると、SA-ISの時間も約4倍になった

第18章では、計算量の良いダブリングが、普通のテキストでは速くなりませんでした。SA-ISは、計算量が良いうえに、普通のテキストでも速いことが分かります。比較をしないので、分岐の予測が外れる場面が少ないためかもしれません。これは**推測**で、計測していません。

英文の1 MiBでは、`std::string::find`の約0.16ミリ秒（第18章）に対して、索引を作るのは約30ミリ秒です。別々の計測なので目安ですが、約200回探せば元が取れます。

## 21.7 いつ使うのか

使うとよいのは、次のような場面です。

- 数十万文字以上のテキストの接尾辞配列を作る
- 同じ文字や同じ文の繰り返しなど、内容を選べないテキストを扱う

向かないのは、次のような場面です。

- テキストが短く、作る時間が問題にならない。`build_naive`なら数行で書ける
- メモリーに余裕がない。この章のコードは、1文字を4バイトの番号に変え、段階ごとに配列を作る。使うメモリーは**未計測**だが、テキストの何倍にもなる
- 本番のソフトウェアで使う。メモリーの使い方まで工夫した、公開されているライブラリを先に調べるほうがよい

## まとめ

- LMSから次のLMSまでに名前を付けると、テキストは半分以下の長さの列になる
- 名前の順序も、LMSを仮の順で置いた誘導ソートで決まる
- 同じ名前があるときだけ、短い列を同じ関数で並べる
- 長さが毎回半分以下になるので、全体の手間は`O(n)`

テキストのすべての部分文字列を扱う方法は、接尾辞配列だけではありません。次の第22章では、1文字ずつ読みながら育てていく、**接尾辞オートマトン**を作ります。

## 練習問題

1. **（手で追う）** `banana`のLMS部分文字列、名前、短い列を求めてください。再帰は必要でしょうか。
2. **（手で追う）** `cabacabac`で、同じことを行ってください。
3. **（コードを変える）** 再帰するたびに、列の長さを記録するコードを書いてください。長さは、本当に毎回半分以下になっているでしょうか。
4. **（計測して考える）** `to_symbols`は、1文字を4バイトに変えます。最初の1回だけ、文字のまま扱えるように`induce`をテンプレートにすると、時間はどう変わるでしょうか。

解答例は[巻末](answers.md#第21章-sa-is)にあります。

## 参考文献

1. Ge Nong, Sen Zhang, Wai Hong Chan. "Linear Suffix Array Construction by Almost Pure Induced-Sorting". *2009 Data Compression Conference*, 193–202, 2009. <https://doi.org/10.1109/DCC.2009.42>
2. Ge Nong, Sen Zhang, Wai Hong Chan. "Two Efficient Algorithms for Linear Time Suffix Array Construction". *IEEE Transactions on Computers*, 60(10):1471–1484, 2011. <https://doi.org/10.1109/TC.2010.188>
