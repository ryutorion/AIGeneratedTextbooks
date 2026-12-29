# 第25章 編集距離

ここまでの検索は、1文字でも違えば「見つからない」と答えました。しかし、人は打ち間違えます。`algorithm`を`algoritm`と打った利用者に、「もしかして」と候補を出すには、**どれくらい似ているか**を数で表す必要があります。

同じ位置の文字を比べるだけでは、うまくいきません。`cat`と`cart`は、`r`を1つ入れただけなのに、3文字目から後ろがずれてしまいます。

この章では、一方を他方に変えるための**編集の回数**で、似ている度合いを測ります。

章を終えると、次のことができるようになります。

- 小さい問題の答えから大きい問題の答えを求める、動的計画法の表を作れる
- 編集距離だけでなく、編集の手順も復元できる
- 必要なメモリーを1行分に減らせる
- テキストの中から、似ている部分を探せる

## 25.1 編集距離

次の3種類の操作を考えます。

- **置換**：1文字を別の文字に変える
- **削除**：1文字を消す
- **挿入**：1文字を入れる

`a`を`b`に変えるのに必要な、最も少ない操作の回数を、**編集距離（edit distance）**と呼びます。この3つの操作による距離は、1965年にこのような誤りを扱う符号を研究したLevenshteinの名前から、**レーベンシュタイン距離**とも呼ばれます［1］。

`flaw`を`lawn`に変えるには、先頭の`f`を消し、末尾に`n`を入れます。編集距離は2です。

### すべてを試すと

最後の1文字に注目します。`a`の最後の文字と`b`の最後の文字に対して、できることは3つです。

1. 最後の文字どうしを対応させる。違えば置換して、1回と数える
2. `a`の最後の文字を消す
3. `b`の最後の文字を入れる

どれを選んでも、残りは**短い文字列どうしの編集距離**です。3つのうち、最も小さいものが答えです。

このまま関数を呼び出すと、3つに分かれ、さらに3つに分かれ、あっという間に数が増えます。ところが、よく見ると、同じ問題を何度も解いています。違う問題は、「`a`の先頭`i`文字と、`b`の先頭`j`文字」の組だけなので、`(m+1)(n+1)`通りしかありません。

小さい問題の答えを表に書き、それを使って大きい問題を解く。この方法を**動的計画法（dynamic programming、DP）**と呼びます。編集距離へのこの使い方は、WagnerとFischerが1974年の論文で示しました［2］。

## 25.2 表を埋める

`cat`を`cart`に変えます。`i`行`j`列には、`cat`の先頭`i`文字を`cart`の先頭`j`文字に変える回数を書きます。

- 一番上の行：空文字列から`j`文字を作るには、`j`回の挿入
- 一番左の列：`i`文字を空にするには、`i`回の削除
- 残り：左上、上、左の3つから求める

```
左上 +（文字が同じなら0、違えば1）
上   + 1    … aの文字を削除
左   + 1    … bの文字を挿入
```

|  | （空） | `c` | `a` | `r` | `t` |
|---|---|---|---|---|---|
| （空） | 0 | 1 | 2 | 3 | 4 |
| `c` | 1 | 0 | 1 | 2 | 3 |
| `a` | 2 | 1 | 0 | 1 | 2 |
| `t` | 3 | 2 | 1 | 1 | 1 |

右下の1が答えです。

**正しさ。** 最も少ない編集の手順では、最後の文字に対して、上の3つのどれかを行っています。その前までの手順も、短い文字列どうしの最も少ない手順でなければなりません。もっと少ない手順があれば、置き換えて全体も減らせるからです。だから、3つの最小値が正しい答えになります。

<!-- file: include/stralgo/edit_distance.hpp -->
```cpp
// 位置(i, j)の値が、aの先頭i文字とbの先頭j文字の編集距離になる表。
class Table {
public:
    Table(std::string_view a, std::string_view b)
        : columns_(b.size() + 1), cells_((a.size() + 1) * columns_) {
        for (std::size_t i = 0; i <= a.size(); ++i) {
            cell(i, 0) = i;
        }
        for (std::size_t j = 0; j <= b.size(); ++j) {
            cell(0, j) = j;
        }
        for (std::size_t i = 1; i <= a.size(); ++i) {
            for (std::size_t j = 1; j <= b.size(); ++j) {
                const std::size_t replace = a[i - 1] == b[j - 1] ? 0 : 1;
                cell(i, j) = std::min(
                    {at(i - 1, j - 1) + replace, at(i - 1, j) + 1, at(i, j - 1) + 1});
            }
        }
    }

    std::size_t at(std::size_t i, std::size_t j) const {
        return cells_[i * columns_ + j];
    }

private:
    std::size_t& cell(std::size_t i, std::size_t j) {
        return cells_[i * columns_ + j];
    }

    std::size_t columns_;
    std::vector<std::size_t> cells_;
};

enum class Kind { keep, replace, erase, insert };

struct Edit {
    Kind kind;
    char from = '\0';  // aの文字。insertでは使わない。
    char to = '\0';    // bの文字。eraseでは使わない。

    bool operator==(const Edit&) const = default;
};

// aをbに変える、最も少ない編集の手順を、先頭から順に返す。
inline std::vector<Edit> edit_script(std::string_view a, std::string_view b) {
    const Table table(a, b);
    std::vector<Edit> edits;
    std::size_t i = a.size();
    std::size_t j = b.size();
    // 表の右下から、最小値を選んだ相手へ戻っていく。
    while (i > 0 || j > 0) {
        const std::size_t now = table.at(i, j);
        if (i > 0 && j > 0 && a[i - 1] == b[j - 1]) {
            edits.push_back({Kind::keep, a[--i], b[--j]});
        } else if (i > 0 && j > 0 && now == table.at(i - 1, j - 1) + 1) {
            edits.push_back({Kind::replace, a[--i], b[--j]});
        } else if (i > 0 && now == table.at(i - 1, j) + 1) {
            edits.push_back({Kind::erase, a[--i], '\0'});
        } else {
            edits.push_back({Kind::insert, '\0', b[--j]});
        }
    }
    std::ranges::reverse(edits);
    return edits;
}
```

`std::min`に波括弧で囲んだ値の一覧を渡すと、3つ以上の最小値が求められます。

## 25.3 手順を復元する

表があれば、**何をどう編集したか**も分かります。右下から始めて、最小値を選んだ相手へ戻ります。

`include/stralgo/edit_distance.hpp`

<!-- file: include/stralgo/edit_distance.hpp -->
```cpp
// aをbに変える、最も少ない編集の手順を、先頭から順に返す。
inline std::vector<Edit> edit_script(std::string_view a, std::string_view b) {
    const Table table(a, b);
    std::vector<Edit> edits;
    std::size_t i = a.size();
    std::size_t j = b.size();
    // 表の右下から、最小値を選んだ相手へ戻っていく。
    while (i > 0 || j > 0) {
        const std::size_t now = table.at(i, j);
        if (i > 0 && j > 0 && a[i - 1] == b[j - 1]) {
            edits.push_back({Kind::keep, a[--i], b[--j]});
        } else if (i > 0 && j > 0 && now == table.at(i - 1, j - 1) + 1) {
            edits.push_back({Kind::replace, a[--i], b[--j]});
        } else if (i > 0 && now == table.at(i - 1, j) + 1) {
            edits.push_back({Kind::erase, a[--i], '\0'});
        } else {
            edits.push_back({Kind::insert, '\0', b[--j]});
        }
    }
    std::ranges::reverse(edits);
    return edits;
}
```

`std::ranges::reverse`は、範囲の順序を逆にします。後ろから集めたので、最後に直します。

最も少ない手順は、1つとは限りません。このコードは、同じ回数なら、置換、削除、挿入の順に優先します。

文字が同じなら、必ず斜めに戻ります。斜めの値は、上や左の値より2以上大きくなることがなく、同じ文字を対応させて損をすることはないからです。最初に書いたコードには「斜めの値と等しいときだけ」という条件も付いていましたが、壊してもテストが失敗せず、不要だと分かったので消しました。

## 25.4 メモリーを減らす

3,000文字どうしなら、表は約900万個の値を持ち、1つ8バイトで約72 MBになります。

値を求めるときに使うのは、1つ上の行と、同じ行の左だけです。距離だけが必要なら、**1行分**を上書きしていけば足ります。

<!-- file: include/stralgo/edit_distance.hpp -->
```cpp
// 編集距離だけを、1行分のメモリーで求める。
inline std::size_t distance(std::string_view a, std::string_view b) {
    if (a.size() < b.size()) {
        std::swap(a, b);
    }
    std::vector<std::size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), std::size_t{0});
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = row[0];  // 左上の値。上書きする前に取っておく。
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t replace = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            diagonal = row[j];
            row[j] = std::min({replace, row[j] + 1, row[j - 1] + 1});
        }
    }
    return row[b.size()];
}
```

`row[j]`には、上書きするまで、1つ上の行の値が入っています。左上の値だけは、先に上書きされてしまうので、`diagonal`に取っておきます。

短いほうを列に選ぶと、必要なメモリーは短いほうの長さで済みます。編集距離は、2つの文字列を入れ替えても同じです。

代わりに、表がないので、手順は復元できません。

| | 時間 | メモリー | 手順の復元 |
|---|---|---|---|
| 表をすべて持つ | `O(mn)` | `O(mn)` | できる |
| 1行だけ持つ | `O(mn)` | `O(min(m, n))` | できない |

## 25.5 テキストの中から探す

2つの文字列全体ではなく、長いテキストの中から、パターンに**似ている部分**を探すこともできます。変えるのは、1か所だけです。

一番上の行を、すべて0にします。パターンをまだ読んでいない状態には、テキストのどこからでも、0回の編集で入れるという意味です。Sellersが1980年の論文で扱った考え方です［3］。

`a cut`から`cat`に似た部分を探します。

|  | （空） | `a` | `␣` | `c` | `u` | `t` |
|---|---|---|---|---|---|---|
| （空） | 0 | 0 | 0 | 0 | 0 | 0 |
| `c` | 1 | 1 | 1 | 0 | 1 | 1 |
| `a` | 2 | 1 | 2 | 1 | 1 | 2 |
| `t` | 3 | 2 | 2 | 2 | 2 | 1 |

一番下の行が、その位置で終わる部分との、最も小さい編集距離です。`t`の列が1なので、1文字違いの`cut`が見つかります。

<!-- file: include/stralgo/edit_distance.hpp -->
```cpp
// patternとの編集距離がlimit以下の部分が終わる位置を、すべて返す。
inline std::vector<Match> find_similar(std::string_view text, std::string_view pattern,
                                       std::size_t limit) {
    const std::size_t m = pattern.size();
    std::vector<std::size_t> column(m + 1);
    std::iota(column.begin(), column.end(), std::size_t{0});
    std::vector<Match> matches;
    if (m <= limit) {
        matches.push_back({0, m});
    }
    for (std::size_t end = 1; end <= text.size(); ++end) {
        std::size_t diagonal = column[0];  // 常に0。どこから始めてもよい。
        for (std::size_t i = 1; i <= m; ++i) {
            const std::size_t replace =
                diagonal + (pattern[i - 1] == text[end - 1] ? 0 : 1);
            diagonal = column[i];
            column[i] = std::min({replace, column[i] + 1, column[i - 1] + 1});
        }
        if (column[m] <= limit) {
            matches.push_back({end, column[m]});
        }
    }
    return matches;
}
```

テキストを横に進むので、今度は1**列**分のメモリーを使います。返すのは終わる位置だけです。始まる位置は、そこから逆向きに同じ計算をすれば求められます。

## 25.6 テストする

正解役は、25.1節の3つの選択を、そのまま再帰で試す関数です。長さ6までの文字列なら、すぐに終わります。手順の復元は、手順のとおりに編集して`b`になることと、編集の数が距離と一致することを確かめます。

コードを5通りに壊すと、すべて見つかりました。

| 壊し方 | 気づいたテスト |
|---|---|
| 一番左の列を0にする | `MatchesDefinition` |
| 左上の値を、上書きした後に取っておく | 3つすべて |
| 復元した手順を、逆の順のまま返す | `MatchesDefinition` |
| 探すとき、位置0の一致を忘れる | `FindSimilar` |
| 探すとき、一番上の行を0にしない | `FindSimilar` |

## 25.7 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[25-edit-distance.json](../bench/results/25-edit-distance.json)にあります。

英文と、約10文字に1文字を変えたものとの、編集距離を求めます。単位はマイクロ秒です。

<!-- bench: 25-edit-distance.json us edit_distance/{c}/{r} 100,1000,3000 table,row,row@distance -->
| 文字数 | 表をすべて持つ | 1行だけ持つ | 編集距離 |
|---|---|---|---|
| 100 | 61.6（2.7%） | 59.3（1.1%） | 12.0 |
| 1,000 | 7,550（1.4%） | 5,860（1.1%） | 88.0 |
| 3,000 | 68,100（2.0%） | 52,600（1.7%） | 290 |

**事実。** 長さを3倍にすると、どちらも時間は約9倍になりました。計算量`O(mn)`のとおりです。2つの方法の差は、2倍未満でした。1行だけ持つ利点は、速さよりもメモリーの少なさにあります。

3,000文字どうしで約50ミリ秒かかります。長い文書や、数万語の辞書と比べるには遅すぎます。次の章で、この計算を大きく速くします。

## 25.8 いつ使うのか

使うとよいのは、次のような場面です。

- 利用者の入力に近い候補を、数百から数千の語から選ぶ
- 記録された文と正解の文を比べ、誤りの割合を求める
- 変更の手順も必要とする、短い文字列の比較

向かないのは、次のような場面です。

- **UTF-8の日本語を、そのまま渡す。** この章のコードは、バイトを1文字と数える。漢字1文字の違いが、最大3回の編集になる。`std::u32string_view`に変えて、コードポイント単位で比べる必要がある（練習問題4）
- 文の順序が入れ替わっている。1文を動かしただけで、多くの削除と挿入に数えられる
- 意味の近さを測りたい。`犬`と`猫`も、`犬`と`机`も、同じ1回の置換になる

C++の標準ライブラリには、編集距離を求める関数はありません。

## まとめ

- 編集距離は、置換、削除、挿入の最小の回数
- 最後の1文字への操作で場合を分けると、短い文字列の答えから求められる
- 表をさかのぼれば手順が、1行だけ持てば少ないメモリーで距離が分かる
- 一番上の行を0にすると、テキストの中から似た部分を探せる

次の第26章では、隣り合う値の**差が小さい**ことに注目し、64行をまとめて計算します。

## 練習問題

1. **（手で追う）** `book`を`back`に変える表を作り、編集の手順を1つ書いてください。
2. **（手で追う）** `flaw`を`lawn`に変える表を作り、25.1節の手順が復元できることを確かめてください。
3. **（コードを変える）** 編集距離が`k`以下かどうかだけを知りたいとします。表の対角線から`k`より離れた場所は、計算しなくても構いません。なぜでしょうか。その考えで、関数を書いてください。
4. **（コードを変える）** `こんにちは`と`こんばんは`の編集距離を、バイト単位とコードポイント単位で求めると、それぞれいくつでしょうか。

解答例は[巻末](answers.md#第25章-編集距離)にあります。

## 参考文献

1. V. I. Levenshtein. "Binary codes capable of correcting deletions, insertions, and reversals". 1965（zbMATHの書誌による）. <https://zbmath.org/3240929>
2. Robert A. Wagner, Michael J. Fischer. "The String-to-String Correction Problem". *Journal of the ACM*, 21(1):168–173, 1974. <https://doi.org/10.1145/321796.321811>
3. Peter H. Sellers. "The Theory and Computation of Evolutionary Distances: Pattern Recognition". *Journal of Algorithms*, 1(4):359–373, 1980. <https://doi.org/10.1016/0196-6774(80)90016-4>
