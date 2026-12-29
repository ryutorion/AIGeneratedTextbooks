# 第24章 FM-index

接尾辞配列で検索するには、テキストと、1文字あたり4バイトの配列が必要でした。10億文字のテキストなら、約5 GBです。

前章のBWTは、テキストを並べ替えただけのものです。大きさは元と同じで、元のテキストにも戻せます。ならば、**BWTだけを持ち、テキストも接尾辞配列も捨てて**、検索できないでしょうか。

2000年にFerraginaとManziniが発表した**FM-index**は、それを実現する索引です［1］。2005年には、同じ2人の論文が学術誌に載っています［2］。

章を終えると、次のことができるようになります。

- パターンを後ろから読んで、行の範囲を絞れる
- 個数と位置を間引いて記録し、大きさと速さを調整できる
- FM-indexと接尾辞配列を、自分の用途に合わせて選べる

## 24.1 後ろから読む

`banana`のBWTを、もう一度見ます。行には、辞書順に並んだ接尾辞が対応します。

| 行 | 接尾辞 | 最後の文字 |
|---|---|---|
| 0 | `$` | `a` |
| 1 | `a$` | `n` |
| 2 | `ana$` | `n` |
| 3 | `anana$` | `b` |
| 4 | `banana$` | `$` |
| 5 | `na$` | `a` |
| 6 | `nana$` | `a` |

`ana`を探します。接尾辞配列のときと同じく、`ana`で始まる行の範囲を求めたいのですが、使えるのは最後の文字だけです。

そこで、パターンを**後ろの文字から**読みます。まず`a`で始まる行、次に`na`で始まる行、最後に`ana`で始まる行を求めます。

`a`で始まる行は、1行目から3行目です。その行のうち、最後の文字が`n`であるものに注目します。最後の文字は、接尾辞の**1つ前の文字**でした。1つ前が`n`なら、そこから始めれば`na`になります。

`n`を先頭に移した行がどこにあるかは、前章のLF写像で分かります。しかも、同じ文字の順序は変わらないので、範囲の中の`n`は、移った先でも**連続した行**になります。だから、範囲の始まりと終わりだけを計算すれば済みます。

```
新しい始まり = cより小さい文字の個数 + 始まりより上の行にある、最後の文字cの個数
新しい終わり = cより小さい文字の個数 + 終わりより上の行にある、最後の文字cの個数
```

終わりは、範囲の次の行の番号です。`$`も1文字と数えます。

| 加えた文字 | ここまでのパターン | 始まり | 終わり | 行の数 |
|---|---|---|---|---|
| 最初 | （空） | 0 | 7 | 7 |
| `a` | `a` | 1 | 4 | 3 |
| `n` | `na` | 5 | 7 | 2 |
| `a` | `ana` | 2 | 4 | 2 |

`ana`で始まる行は2行なので、2回現れます。この方法を**後方検索（backward search）**と呼びます。

<!-- file: include/stralgo/fm_index.hpp -->
```cpp
    // patternで始まる行の範囲を、後ろの文字から順に絞る。
    std::pair<std::size_t, std::size_t> range(std::string_view pattern) const {
        std::size_t begin = 0;
        std::size_t end = bwt_.last.size() + 1;
        for (std::size_t i = pattern.size(); i-- > 0 && begin < end;) {
            begin = first_[to_index(pattern[i])] + occurrences(pattern[i], begin);
            end = first_[to_index(pattern[i])] + occurrences(pattern[i], end);
        }
        return {begin, end};
    }
```

パターンの1文字につき、個数を2回調べるだけです。テキストの長さは関係ありません。`begin < end`でなくなれば、パターンは現れないので、途中で終わります。

## 24.2 個数を間引いて記録する

残る問題は、「ある行より上に、文字`c`が何個あるか」をどう求めるかです。

毎回数えると、長いテキストでは遅すぎます。すべての行で、すべての文字の個数を記録すると、大きすぎます。

間を取ります。**256文字ごと**に、それまでの個数を記録しておきます。必要になったら、手前の記録から数え始めます。数えるのは、最大で255文字です。

`include/stralgo/fm_index.hpp`

<!-- file: include/stralgo/fm_index.hpp -->
```cpp
    // 0行目からrow-1行目までの最後の文字に、cが現れる回数。
    std::size_t occurrences(char c, std::size_t row) const {
        const std::uint32_t code = code_[to_index(c)];
        if (code == absent) {
            return 0;
        }
        const std::size_t at = row <= bwt_.primary ? row : row - 1;
        const std::size_t block = at / options_.checkpoint;
        const auto from = bwt_.last.begin() +
                          static_cast<std::ptrdiff_t>(block * options_.checkpoint);
        const auto to = bwt_.last.begin() + static_cast<std::ptrdiff_t>(at);
        return counts_[block * kinds_ + code] +
               static_cast<std::size_t>(std::count(from, to, c));
    }
```

`std::count`は、範囲にある、指定した値の個数を数える標準の関数です。

記録する個数は、テキストに実際に現れる文字の分だけにします。`code_`は、文字から、記録の中の番号を引く表です。現れない文字なら、すぐに0を返します。

## 24.3 位置を間引いて記録する

後方検索で分かるのは、行の範囲だけです。テキストのどこに現れるかは、接尾辞配列がないと分かりません。

ここでも間引きます。**開始位置が32の倍数**の行にだけ、位置を記録します。記録のない行では、LF写像で1文字ずつ前へ戻ります。

- `k`回戻って、位置`p`が記録された行に着いた
- ならば、元の位置は`p + k`

位置は1ずつ減るので、最大31回戻れば、必ず32の倍数の位置に着きます。

<!-- file: include/stralgo/fm_index.hpp -->
```cpp
    // rowの接尾辞の開始位置を求める。
    std::size_t locate(std::size_t row) const {
        std::size_t steps = 0;
        while (!is_marked(row)) {
            row = previous_row(row);
            ++steps;
        }
        const std::uint64_t below = marks_[row / 64] & ((1ull << (row % 64)) - 1);
        const std::size_t k =
            marks_before_[row / 64] + static_cast<std::size_t>(std::popcount(below));
        return samples_[k] + steps;
    }
```

記録がある行には、1ビットの印を付けています。その行の記録が何番目かは、それより前にある印の数で決まります。64行ごとの合計と、残りのビットを`std::popcount`で数えた値を足します。`std::popcount`は、整数の中の1のビットを数える、C++20の関数です。

## 24.4 テストする

正解役は、これまでと同じ、すべての位置を調べる方法です。記録の間隔を4通りに変え、どの間隔でも同じ答えになることを確かめます。間隔が1なら、間引かない場合になります。

`tests/fm_index_test.cpp`

<!-- file: tests/fm_index_test.cpp -->
```cpp
// 間隔を変えても答えは同じ。64行の区切りをまたぐ長さまで試す。
TEST(FmIndex, MatchesReference) {
    using namespace std::string_view_literals;
    std::mt19937 engine(20261229);
    for (const std::string_view alphabet : {"a"sv, "ab"sv, "\0az\x80\xff"sv}) {
        for (const fm_index::Options options :
             {fm_index::Options{1, 1}, fm_index::Options{4, 3},
              fm_index::Options{64, 200}, fm_index::Options{}}) {
            for (int trial = 0; trial < 60; ++trial) {
                const std::string text =
                    random_text(engine, random_size(engine, 150), alphabet);
                const fm_index::Index index(text, options);
                for (int query = 0; query < 10; ++query) {
                    const std::string pattern =
                        random_text(engine, random_size(engine, 5), alphabet);
                    const auto expected = expected_positions(text, pattern);
                    ASSERT_EQ(index.find_all(pattern), expected)
                        << ::testing::PrintToString(text) << ' '
                        << ::testing::PrintToString(pattern);
                    ASSERT_EQ(index.count(pattern), expected.size());
                }
            }
        }
    }
}
```

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| パターンを前から読む | 見つけた |
| `$`の行のずれを直さない | 見つけた |
| 戻った回数を足さない | 見つけた |
| 自分の印も数える | ASanが範囲外の読み取りを報告した |
| 現れない文字を確かめない | ASanが範囲外の読み取りを報告した |
| 0行目の位置を間違える | `MatchesReference`だけが見つけた |
| 長さが間隔の倍数のとき、最後の記録を忘れる | `MatchesReference`だけが見つけた |

## 24.5 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[24-fm-index.json](../bench/results/24-fm-index.json)にあります。

テキストは、すべて1 MiBです。

### 大きさ

1文字あたりのバイト数です。接尾辞配列にはテキストを含めました。FM-indexは、テキストがなくても検索できるので、含めていません。間隔は、個数が256、位置が32です。

<!-- bench: 24-fm-index.json ns index_build/{c}/{r} english,japanese,dna,random256 suffix_array@bytes,fm@bytes,automaton@bytes -->
| テキスト | 接尾辞配列 | FM-index | 接尾辞オートマトン |
|---|---|---|---|
| 英文 | 5.00 | 1.88 | 75.9 |
| 日本語文 | 5.00 | 2.43 | 81.4 |
| DNA | 5.00 | 1.38 | 87.0 |
| 256種類のランダム | 5.00 | 5.32 | 60.5 |

**事実。** FM-indexは、DNAでは接尾辞配列の約3.6分の1、英文では約2.7分の1になりました。一方、256種類の文字がすべて現れるテキストでは、接尾辞配列より大きくなりました。個数の記録が、文字の種類だけ必要になるからです。

### 出現回数を調べる

単位はナノ秒です。

<!-- bench: 24-fm-index.json ns index_count/{c}/{r} english/4,english/16,english/64,dna/4,dna/16,dna/64 suffix_array,fm,automaton -->
| テキスト、パターン長 | 接尾辞配列 | FM-index | 接尾辞オートマトン |
|---|---|---|---|
| 英文、4 | 148（0.8%） | 39.8（1.1%） | 10.6（1.1%） |
| 英文、16 | 147（1.5%） | 184（1.5%） | 27.6（1.3%） |
| 英文、64 | 159（1.0%） | 812（2.5%） | 165（1.1%） |
| DNA、4 | 153（3.9%） | 34.0（2.6%） | 7.99（3.3%） |
| DNA、16 | 106（2.5%） | 180（2.7%） | 29.4（3.5%） |
| DNA、64 | 103（1.9%） | 787（2.7%） | 148（2.1%） |

**事実。** FM-indexの時間は、パターンの長さにほぼ比例しました。長さ4では、接尾辞配列の2倍以上の速さ、長さ64では約5倍から約8倍の遅さです。長さ16では、差は2倍未満でした。

### 位置を取り出す

英文から、1,001か所に現れるパターンの、すべての位置を取り出します。単位はマイクロ秒です。右の列は、1文字あたりのバイト数です。

<!-- bench: 24-fm-index.json us index_locate/{r}/english/16 fm_sample4,fm_sample32,fm_sample256,fm_checkpoint64,fm_checkpoint1024 x,x@bytes -->
| 間隔（位置、個数） | 時間 | 大きさ |
|---|---|---|
| 4、256 | 31.4（1.3%） | 2.75 |
| 32、256 | 313（5.3%） | 1.88 |
| 256、256 | 2,890（6.0%） | 1.77 |
| 32、64 | 297（2.5%） | 3.57 |
| 32、1024 | 369（1.4%） | 1.46 |

接尾辞配列では、同じ処理が次の時間で終わりました。

<!-- bench: 24-fm-index.json us index_locate/{r}/english/16 suffix_array x -->
| 索引 | 時間 |
|---|---|
| 接尾辞配列 | 9.23（2.0%） |

**事実。**

- 位置の間隔を4、32、256と8倍ずつ広げると、時間は約10倍、約9倍に増えた。大きさは、2.75バイトから1.77バイトまでしか減らなかった
- 個数の間隔を64から1024に広げると、大きさは半分以下になった。時間の差は2倍未満だった
- 標準の間隔（32、256）では、接尾辞配列の約34倍の時間がかかった

1か所の位置を求めるために、離れた行を次々に読むからです。

## 24.6 いつ使うのか

使うとよいのは、次のような場面です。

- テキストが大きく、接尾辞配列がメモリーに入らない
- 文字の種類が少ない。DNAは4種類しかなく、特に小さくなる
- 出現回数だけを知りたいか、取り出す位置が少ない

向かないのは、次のような場面です。

- 大量の位置を取り出す。接尾辞配列のほうがずっと速い
- 文字の種類が多い。もっと複雑な構造（ウェーブレット木など）が必要になる。この本では扱わない
- テキストが変わる。BWTの作り直しになる
- 作るときのメモリーも足りない。この章のコードは、作る途中で接尾辞配列を使う

索引から元のテキストを取り出すこともできます。LF写像で戻りながら、文字を読めばよいからです。

### 第4部のまとめ

| 索引 | 大きさ | 得意なこと |
|---|---|---|
| 接尾辞配列 | 1文字5バイト（テキストを含む） | 位置を大量に取り出す。まず試す基準 |
| 接尾辞オートマトン | 1文字60〜87バイト | 末尾へ加えながら検索する。短いパターン |
| FM-index | 1文字1.4〜5.3バイト | 小さく持つ。文字の種類が少ないテキスト |

どれも、同じテキストを何度も検索するときのものです。数回なら、`std::string::find`で足ります。

## まとめ

- パターンを後ろから読むと、BWTだけで行の範囲を絞れる
- 個数と位置は、間引いて記録し、足りない分は計算で補う
- 間隔を変えると、大きさと速さを交換できる
- 出現回数は速いが、位置を取り出すのは遅い

第4部は、これで終わりです。ここまでの検索は、どれも**ぴったり同じ**文字列を探しました。第5部では、打ち間違いを含む、**似ている**文字列を扱います。

## 練習問題

1. **（手で追う）** `banana`の表を使って、`nan`と`nab`を後方検索してください。
2. **（手で追う）** `banana`で、位置が3の倍数（0、3、6）の行だけに記録があるとします。5行目の接尾辞の開始位置を、LF写像で求めてください。
3. **（コードを変える）** 索引から、元のテキストの指定した範囲を取り出すには、どうすればよいでしょうか。いまの`Index`にない情報は何ですか。
4. **（計測して考える）** DNAは4種類の文字なので、1文字を2ビットで表せます。最後の文字をそのように持つと、大きさはいくつになるでしょうか。個数を数える処理は、どう変えればよいでしょうか。

解答例は[巻末](answers.md#第24章-fm-index)にあります。

## 参考文献

1. Paolo Ferragina, Giovanni Manzini. "Opportunistic Data Structures with Applications". *Proceedings of the 41st Annual Symposium on Foundations of Computer Science*, 390–398, 2000. <https://doi.org/10.1109/SFCS.2000.892127>
2. Paolo Ferragina, Giovanni Manzini. "Indexing Compressed Text". *Journal of the ACM*, 52(4):552–581, 2005. <https://doi.org/10.1145/1082036.1082039>
