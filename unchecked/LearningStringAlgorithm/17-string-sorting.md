# 第17章 文字列のソート

第14章から第16章まで、比べる相手として**並べ替えた語の配列**が何度も登場しました。この章では、その並べ替え自体を考えます。

標準の`std::sort`に文字列を渡せば、正しく並びます。ただし、`std::sort`は、2つの語を比べて順序を決める**比較ソート**です。次のような語を並べるとき、無駄が目立ちます。

```
C:/project/source/apple
C:/project/source/banana
C:/project/source/cherry
```

どの2つを比べても、先頭の`C:/project/source/`を読み直します。一度読めば、すべて同じだと分かるはずです。

この章では、2つの語を比べる代わりに、**1文字ずつ読んで、同じ文字の組に分ける**方法を作ります。

章を終えると、次のことができるようになります。

- 比較ソートが同じ接頭辞を読み直す回数を、数えて示せる
- MSD基数ソートとmultikey quicksortを作れる
- 読む文字が減っても、速くなるとは限らないことを、計測から説明できる

## 17.1 1文字ずつ分ける

`cat`、`car`、`dog`、`ca`、`cab`の5語を並べます。まず、1文字目だけを見て分けます。

| 見る文字 | 分ける語 | 結果 |
|---|---|---|
| 1文字目 | cat car dog ca cab | c: cat car ca cab、d: dog |
| 2文字目 | cat car ca cab | a: cat car ca cab |
| 3文字目 | cat car ca cab | 終わり: ca、b: cab、r: car、t: cat |

`c`の組は、すべて`d`の組より前に来ます。だから、組の中だけを並べれば済みます。組の中では1文字目が同じなので、もう読む必要がありません。

語が途中で終わる場合は、「終わり」という特別な文字があると考え、どの文字よりも前に置きます。`ca`は`cab`の前に来ます。

最後に組を順につなげると、`ca`、`cab`、`car`、`cat`、`dog`になります。

このように、上位の文字から順に分ける方法を、**MSD基数ソート（most significant digit radix sort）**と呼びます。McIlroyたちが1993年に、実装の工夫を詳しく調べています［1］。

### 正しさ

繰り返しの間、次の性質が保たれます。

1. 1つの組に入っている語は、先頭の`depth`文字がすべて同じ
2. 前にある組の語は、後ろにある組の語より、必ず小さい

分ける前に成り立っていれば、`depth`文字目で分けた後も、`depth`を1増やして成り立ちます。最後には、どの組も1語か、すべて等しい語だけになります。

## 17.2 MSD基数ソートのコード

1文字を番号にする関数です。`on_read`は、文字を読むたびに呼ばれます。読んだ回数を、公開するコードそのもので数えるためです。

`include/stralgo/string_sort.hpp`

<!-- file: include/stralgo/string_sort.hpp -->
```cpp
// depth文字目の番号を返す。語が終わっていれば0、文字なら1から256。
template <class OnRead>
std::size_t code_at(std::string_view word, std::size_t depth, OnRead& on_read) {
    if (depth == word.size()) {
        return 0;
    }
    on_read();
    return to_index(word[depth]) + 1;
}
```

<!-- file: include/stralgo/string_sort.hpp -->
```cpp
// 先頭の文字から順に、同じ文字の組に分配していく。
template <class OnRead = IgnoreRead>
void msd_radix_sort(std::span<std::string_view> words, OnRead on_read = {}) {
    std::vector<std::string_view> buffer(words.size());
    std::vector<std::uint16_t> codes(words.size());
    std::vector<detail::Task> tasks{{words, 0}};
    while (!tasks.empty()) {
        const auto [range, depth] = tasks.back();
        tasks.pop_back();
        if (range.size() <= detail::small) {
            detail::insertion_sort(range, depth, on_read);
            continue;
        }
        // begins[c]は、文字cの組が始まる位置になる。
        std::array<std::size_t, detail::codes + 1> begins{};
        for (std::size_t i = 0; i < range.size(); ++i) {
            const std::size_t code = detail::code_at(range[i], depth, on_read);
            codes[i] = static_cast<std::uint16_t>(code);
            ++begins[code + 1];
        }
        for (std::size_t c = 0; c < detail::codes; ++c) {
            begins[c + 1] += begins[c];
        }
        std::array<std::size_t, detail::codes + 1> next = begins;
        for (std::size_t i = 0; i < range.size(); ++i) {
            buffer[next[codes[i]]++] = range[i];
        }
        std::copy_n(buffer.begin(), range.size(), range.begin());
        // 0番は、ここで終わった語の組。すべて等しいので、もう並べなくてよい。
        for (std::size_t c = 1; c < detail::codes; ++c) {
            const std::size_t size = begins[c + 1] - begins[c];
            if (size > 1) {
                tasks.push_back({range.subspan(begins[c], size), depth + 1});
            }
        }
    }
}
```

`begins`には、最初に番号ごとの個数を数えます。それを順に足すと、組が始まる位置になります。その位置へ、語を順に書き写します。このように個数を数えて置き場所を決める方法を、**計数ソート（counting sort）**と呼びます。

気を付ける点が3つあります。

- **小さい組は、挿入ソートに切り替える。** 2語を分けるために257個の欄を用意するのは、割に合わない。16語以下なら、`depth`文字目から先だけを比べて並べる
- **再帰を使わない。** 接頭辞が2万文字共通なら、関数の呼び出しが2万段になる。呼び出しに使えるメモリーは限られているので、残りの仕事を`std::vector`に積む
- **動かすのは語ではなく`std::string_view`。** 文字そのものは動かないので、語が長くても1回の移動は16バイトで済む

## 17.3 3つに分ける

MSD基数ソートは、組ごとに257個の欄を使います。組の中の文字が2、3種類しかなければ、ほとんどが空きです。

**multikey quicksort**は、257個ではなく3つに分けます。基準の1文字を選び、`depth`文字目がそれより**小さい**、**等しい**、**大きい**の3つです。BentleyとSedgewickが、1997年の論文で発表しています［2］。

- 小さい組と大きい組は、同じ`depth`のまま、もう一度分ける
- 等しい組は、その文字を読み終えたので、`depth`を1つ進める

普通のクイックソートとの違いは、比べるのが語全体ではなく1文字であることと、等しい組だけ次の文字へ進むことです。

<!-- file: include/stralgo/string_sort.hpp -->
```cpp
// 1文字を基準に、小さい、等しい、大きいの3つに分ける。
template <class OnRead = IgnoreRead>
void multikey_quicksort(std::span<std::string_view> words, OnRead on_read = {}) {
    std::vector<detail::Task> tasks{{words, 0}};
    while (!tasks.empty()) {
        const auto [range, depth] = tasks.back();
        tasks.pop_back();
        if (range.size() <= detail::small) {
            detail::insertion_sort(range, depth, on_read);
            continue;
        }
        const auto code = [&](std::size_t i) {
            return detail::code_at(range[i], depth, on_read);
        };
        // 先頭、中央、末尾の3つの真ん中を、基準にする。
        const std::size_t a = code(0);
        const std::size_t b = code(range.size() / 2);
        const std::size_t c = code(range.size() - 1);
        const std::size_t pivot = std::max(std::min(a, b), std::min(std::max(a, b), c));
        // [0, less)は小さい、[less, i)は等しい、[greater, 末尾)は大きい。
        std::size_t less = 0;
        std::size_t i = 0;
        std::size_t greater = range.size();
        while (i < greater) {
            const std::size_t current = code(i);
            if (current < pivot) {
                std::swap(range[less++], range[i++]);
            } else if (current > pivot) {
                std::swap(range[i], range[--greater]);
            } else {
                ++i;
            }
        }
        tasks.push_back({range.first(less), depth});
        tasks.push_back({range.subspan(greater), depth});
        if (pivot != 0) {
            tasks.push_back({range.subspan(less, greater - less), depth + 1});
        }
    }
}
```

基準が0、つまり「終わり」のときは、等しい組の語はすべて同じです。それ以上は並べません。

基準の選び方が悪いと、分け方が偏って遅くなります。先頭、中央、末尾の真ん中の値を使うと偏りにくくなりますが、**最悪の場合の保証はありません**。

## 17.4 手間を数える

語の数を`n`、語を区別するために最低限読む必要のある文字の合計を`D`とします。

| 方法 | 文字を読む回数 | 追加のメモリー |
|---|---|---|
| 比較ソート | 比較が約`n log n`回。1回ごとに、共通の接頭辞を先頭から読む | わずか |
| MSD基数ソート | `D`に比例。ただし、組ごとに257個の欄を調べる手間が加わる | 語の数に比例 |
| multikey quicksort | 平均では、`D`に`n log n`の程度を足したもの | わずか（残りの仕事の一覧） |

## 17.5 テストする

正解役は、`std::sort`の結果です。文字の種類を絞ったランダムな語を、2語から300語まで試します。挿入ソートに切り替わる16語の前後も含めます。

速さに関わる間違いは、結果を比べても見つかりません。そこで、文字を読む回数も確かめます。

`tests/string_sort_test.cpp`

<!-- file: tests/string_sort_test.cpp -->
```cpp
// 共通の接頭辞1000文字を、比べるたびに読み直してはいけない。
TEST(StringSort, ReadsCommonPrefixOnlyFewTimes) {
    std::vector<std::string> texts;
    for (int i = 0; i < 100; ++i) {
        const char pair = static_cast<char>(i / 2);
        const char last = static_cast<char>('z' - i % 2);
        texts.push_back(std::string(1000, 'x') + pair + last);
    }
    std::size_t reads = 0;
    const auto count = [&] { ++reads; };
    Words words(texts.begin(), texts.end());
    string_sort::msd_radix_sort(words, count);
    EXPECT_LE(reads, 100u * 1010u);
    reads = 0;
    words.assign(texts.begin(), texts.end());
    string_sort::multikey_quicksort(words, count);
    EXPECT_LE(reads, 100u * 1100u);
}
```

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 気づいたテスト |
|---|---|
| 「終わり」と、番号0の文字を区別しない | `MatchesStdSort` |
| 文字を符号付きのまま番号にする | `MatchesStdSort` |
| 0番の文字の組を並べ忘れる | `MatchesStdSort` |
| 挿入ソートで、先頭から比べ直す | `ReadsCommonPrefixOnlyFewTimes`だけ |
| 1文字飛ばして進む | ASanが範囲外の読み取りを報告 |
| 入れ替えた語を、調べずに進む | `MatchesStdSort`、`LongCommonPrefix` |
| 小さい組を並べ忘れる | `MatchesStdSort`、`LongCommonPrefix` |

4番目の間違いは、最初に書いたテストでは見つかりませんでした。結果は正しく、遅くなるだけだからです。回数を確かめるテストを、後から加えました。

## 17.6 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[17-string-sorting.json](../bench/results/17-string-sorting.json)にあります。

語は、`bench/support/words`で作ったものです。第16章の3種類に、音節の語の前に100個の`x`を付けた語を加えました。実際の辞書やファイル名ではありません。

**予想。** 共通の接頭辞が長いほど、`std::sort`は不利になるはずです。

### 読んだ文字の数

語1つあたり、文字を何回読んだかを数えました。`std::sort`には、1文字ずつ比べる関数を渡しています。

<!-- bench: 17-string-sorting.json ns sort/{c}/{r} syllable/1000,syllable/10000,syllable/100000,random/100000,path/100000,shared/100000 std@reads,msd@reads,multikey@reads -->
| 語 | `std::sort` | MSD基数ソート | multikey quicksort |
|---|---|---|---|
| 音節の語、1,000語 | 65.0 | 5.90 | 15.2 |
| 音節の語、10,000語 | 120 | 13.9 | 23.9 |
| 音節の語、100,000語 | 194 | 9.48 | 22.8 |
| ランダムな語、100,000語 | 116 | 7.24 | 20.5 |
| パスの形の語、100,000語 | 453 | 20.8 | 35.4 |
| 先頭100文字が共通の語、100,000語 | 5,440 | 109 | 123 |

**事実。** 予想どおり、`std::sort`が最も多く読みました。先頭100文字が共通の語では、MSD基数ソートの約50倍です。

### 時間

元の語の並びを書き写す時間も含みます。単位はミリ秒です。

<!-- bench: 17-string-sorting.json ms sort/{c}/{r} syllable/1000,syllable/10000,syllable/100000,random/100000,path/100000,shared/100000 std,msd,multikey -->
| 語 | `std::sort` | MSD基数ソート | multikey quicksort |
|---|---|---|---|
| 音節の語、1,000語 | 0.0843（1.7%） | 0.0415（1.5%） | 0.0196（1.1%） |
| 音節の語、10,000語 | 1.47（2.0%） | 0.336（2.9%） | 0.574（4.8%） |
| 音節の語、100,000語 | 17.7（1.9%） | 4.31（1.2%） | 7.84（1.0%） |
| ランダムな語、100,000語 | 12.3（1.0%） | 2.31（2.9%） | 7.19（2.3%） |
| パスの形の語、100,000語 | 16.8（4.2%） | 17.3（4.2%） | 9.29（2.1%） |
| 先頭100文字が共通の語、100,000語 | 23.3（4.2%） | 52.7（3.8%） | 25.8（8.8%） |

**事実。**

- ランダムな語と音節の語では、MSD基数ソートが`std::sort`の2倍以上の速さだった。100,000語のランダムな語では約5倍である
- 先頭100文字が共通の語では、**予想と逆**に、MSD基数ソートが`std::sort`の2倍以上の時間を使った。読んだ文字は約50分の1だったのに、である
- パスの形の語では、MSD基数ソートと`std::sort`の差は2倍未満だった
- multikey quicksortは、どの語でも、`std::sort`と同じ程度か、それより速かった

なぜ、読む文字が少ないのに遅いのでしょうか。確かめられる事実は、1文字を読む手間が違うことです。`std::sort`が使う`std::string_view`の比較は、連続した文字をまとめて比べる標準の関数を使います。MSD基数ソートは、1文字進むたびに、すべての語を順番に訪れ、配列を書き写します。

multikey quicksortも、共通の100文字を読むために、すべての語を100回訪れます。それでも、時間はMSD基数ソートの約半分でした。共通の文字を読むときに、語を動かさないからです。**推測**ですが、MSD基数ソートが遅い理由の多くは、並びが変わらないのに、100回とも配列へ書き写して戻すことでしょう。処理ごとの時間は計測していません。

第5章から何度も見たように、**操作の回数が減ることと、速くなることは別**です。

## 17.7 いつ使うのか

| 場面 | 選ぶもの |
|---|---|
| 特に困っていない | `std::sort` |
| 大量の語を並べる時間が、計測で問題になった | multikey quicksortを試し、自分のデータで測る |
| 短く、先頭から違いやすい語が大量にある | MSD基数ソートも試す |

向かないのは、次のような場面です。

- 数百語しかない。どの方法でも、すぐに終わる
- 五十音順や、大文字と小文字を区別しない順に並べたい。この章の方法は、バイトの値の順にしか並べない
- 基準の文字を偏らせるように、他人が入力を選べる。multikey quicksortには最悪の場合の保証がない

## まとめ

- 比較ソートは、共通の接頭辞を比べるたびに読み直す
- 1文字ずつ分ければ、読み終えた文字を二度と読まなくて済む
- MSD基数ソートは257個に、multikey quicksortは3つに分ける
- 読む文字を50分の1に減らしても、遅くなる場合があった

第3部は、これで終わりです。第4部では、探すテキストのほうを前もって整理し、**索引**を付けます。次の第18章では、テキストのすべての接尾辞を並べ替えます。接尾辞どうしは、長い共通部分を持つことがあります。この章で見た困りごとが、もっと極端な形で現れます。

## 練習問題

1. **（手で追う）** `to`、`tea`、`ten`、`te`、`i`の5語を、17.1節と同じ表を作って並べてください。
2. **（コードを変える）** 語の長さがすべて同じなら、**末尾**の文字から順に分配しても並べられます。この方法を書いてください。分配のたびに、同じ文字の語の順序を変えてはいけません。なぜでしょうか。
3. **（計測して考える）** 挿入ソートに切り替える大きさを、16から2と64に変えて計測してください。どの語で、どう変わるでしょうか。
4. **（計測して考える）** すべての語の共通の接頭辞を最初に1回だけ求め、`depth`をそこから始めるように変えると、「先頭100文字が共通の語」の時間はどうなるでしょうか。

解答例は[巻末](answers.md#第17章-文字列のソート)にあります。

## 参考文献

1. Peter M. McIlroy, Keith Bostic, M. Douglas McIlroy. "Engineering Radix Sort". *Computing Systems*, 6(1):5–27, 1993. <https://static.usenix.org/publications/compsystems/1993/win_mcilroy.pdf>
2. Jon L. Bentley, Robert Sedgewick. "Fast Algorithms for Sorting and Searching Strings". *Proceedings of the Eighth Annual ACM-SIAM Symposium on Discrete Algorithms*, 360–369, 1997. <https://www.cs.princeton.edu/~rs/strings/paper.pdf>
