# 第27章 LCSと差分表示

ソースコードを書き換えたとき、`git diff`は、変わった行だけを示してくれます。どうやって、変わった行を見つけているのでしょうか。

同じ行番号どうしを比べると、1行入れただけで、その後のすべてが「違う」になります。第25章と同じ問題です。

ただし、今回は条件が違います。

- 比べる単位は、文字ではなく**行**
- 知りたいのは距離ではなく、**どこがどう変わったか**
- たいていの変更は小さい。1万行のうち、違うのは数行だけ

3つ目が、この章の鍵です。**違いが少ないほど速く終わる**方法を作ります。

章を終えると、次のことができるようになります。

- 最長共通部分列から、差分を作れる
- 差分を、格子の上の最短経路として考えられる
- 違いが少ないときに速い理由と、多いときに遅い理由を説明できる
- 行単位のdiffを作れる

## 27.1 残せるものを最も多く残す

差分では、置換を使いません。変わった行は、「古い行を削除し、新しい行を挿入した」と考えます。操作は、削除と挿入の2つだけです。

編集を最も少なくするには、**そのまま残す行を最も多く**すればよいことになります。順序を保ったまま、両方に共通して現れる列を**共通部分列**と呼び、最も長いものを**最長共通部分列（longest common subsequence、LCS）**と呼びます。部分文字列と違い、続いている必要はありません。

`abcd`と`acbd`のLCSは、長さ3です。`abd`と`acd`の2つがあります。長さがそれぞれ`N`と`M`で、LCSの長さが`L`なら、編集の回数は`N + M - 2L`です。ここでは4 + 4 − 6 = 2回です。

LCSの長さは、第25章と同じ動的計画法で求められます。今回は、後ろから埋めます。`i`行`j`列の値は、「`i`番目以降と`j`番目以降の、LCSの長さ」です。

|  | `a` | `c` | `b` | `d` | （終わり） |
|---|---|---|---|---|---|
| `a` | 3 | 2 | 2 | 1 | 0 |
| `b` | 2 | 2 | 2 | 1 | 0 |
| `c` | 2 | 2 | 1 | 1 | 0 |
| `d` | 1 | 1 | 1 | 1 | 0 |
| （終わり） | 0 | 0 | 0 | 0 | 0 |

左上から始めて、同じ要素なら残し、違えば、値の大きいほうへ進みます。

`include/stralgo/diff.hpp`

<!-- file: include/stralgo/diff.hpp -->
```cpp
// すべての組の表を作り、最長共通部分列を残す差分を求める。
inline std::vector<Edit> lcs_diff(Items a, Items b) {
    const std::size_t columns = b.size() + 1;
    // 位置(i, j)の値は、aのi番目以降とbのj番目以降の、共通部分列の長さ。
    std::vector<std::uint32_t> length((a.size() + 1) * columns);
    for (std::size_t i = a.size(); i-- > 0;) {
        for (std::size_t j = b.size(); j-- > 0;) {
            length[i * columns + j] = a[i] == b[j]
                                          ? length[(i + 1) * columns + j + 1] + 1
                                          : std::max(length[(i + 1) * columns + j],
                                                     length[i * columns + j + 1]);
        }
    }
    std::vector<Edit> edits;
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() || j < b.size()) {
        if (i < a.size() && j < b.size() && a[i] == b[j]) {
            edits.push_back({Kind::keep, i++});
            ++j;
        } else if (j == b.size() || (i < a.size() && length[(i + 1) * columns + j] >=
                                                         length[i * columns + j + 1])) {
            edits.push_back({Kind::erase, i++});
        } else {
            edits.push_back({Kind::insert, j++});
        }
    }
    return edits;
}
```

後ろから埋めておくと、差分を先頭から順に作れるので、最後に逆にする必要がありません。

問題は、表の大きさです。10万行どうしなら、100億個の値が必要になります。1行しか違わなくても、すべてを計算します。

## 27.2 格子の上を進む

見方を変えます。横に`a`、縦に`b`を並べた格子を考えます。左上の`(0, 0)`から、右下の`(N, M)`まで進みます。

- 右へ1つ進む：`a`の要素を1つ**削除**する
- 下へ1つ進む：`b`の要素を1つ**挿入**する
- 斜めに進む：要素が同じなので、そのまま**残す**

右と下は1回の編集、斜めは0回です。**編集が最も少ない道**が、求める差分です。この格子を**編集グラフ**と呼びます。

`x - y`が同じ場所は、斜めの線に並びます。これを**対角線**`k = x - y`と呼びます。右へ進むと`k`は1増え、下へ進むと1減り、斜めに進んでも変わりません。

## 27.3 少ない編集から順に試す

Myersが1986年に発表した方法［1］は、編集の回数`d`を0、1、2と増やしながら、**`d`回で行ける最も遠い場所**を、対角線ごとに記録します。

1. `d`回目では、隣の対角線から、右か下へ1つ進む。遠くまで進めるほうを選ぶ
2. そこから、同じ要素が続く限り、斜めに進む。回数は増えない
3. 右下に着いたら終わり。その`d`が、最も少ない編集の回数

`abcd`から`acbd`への例です。

| 編集の回数 | 対角線ごとの、最も遠い場所 (x, y) |
|---|---|
| 0 | k=0: (1, 1) |
| 1 | k=-1: (2, 3)　k=1: (3, 2) |
| 2 | k=-2: (2, 4)　k=0: (4, 4) |

2回の編集で、右下の`(4, 4)`に着きました。

**なぜ、最も遠い場所だけでよいのか。** 同じ対角線の上なら、遠くにいるほうが有利です。近い場所からある回数で右下に着けるなら、遠い場所からは、同じ回数以内で着けます。だから、近い場所を覚えておく必要はありません。

`d`回で行ける対角線は、`-d`から`d`までの1つおきです。1回ごとに偶数と奇数が入れ替わるので、1本の配列を上書きしながら使えます。

違いの数を`D`とすると、斜めに進む手間を含めて、最悪の場合の時間は`O((N + M)D)`です。`D`が小さければ、読むだけの時間に近づきます。

## 27.4 コード

<!-- file: include/stralgo/diff.hpp -->
```cpp
// 編集グラフの最短経路を、編集の少ないほうから順に探す。
inline std::vector<Edit> myers_diff(Items a, Items b) {
    const auto n = static_cast<std::ptrdiff_t>(a.size());
    const auto m = static_cast<std::ptrdiff_t>(b.size());
    // reach[k]は、対角線k（x - y = k）で、最も遠くまで進めたx。
    std::vector<std::ptrdiff_t> storage(2 * a.size() + 2 * b.size() + 3);
    const auto reach = storage.begin() + n + m + 1;
    // d回の編集で進む前の、対角線-dからdまでの値。
    std::vector<std::vector<std::ptrdiff_t>> history;

    // 下（bの1つを挿入）から来たなら真、左（aの1つを削除）から来たなら偽。
    const auto from_above = [](std::ptrdiff_t k, std::ptrdiff_t d, auto row) {
        return k == -d || (k != d && row[k - 1] < row[k + 1]);
    };

    std::ptrdiff_t d = 0;
    for (bool found = false; !found; ++d) {
        history.emplace_back(reach - d - 1, reach + d + 2);
        for (std::ptrdiff_t k = -d; k <= d && !found; k += 2) {
            std::ptrdiff_t x =
                from_above(k, d, reach) ? reach[k + 1] : reach[k - 1] + 1;
            std::ptrdiff_t y = x - k;
            if (d == 0) {
                x = 0;
                y = 0;
            }
            // 同じものが続く間は、編集なしで斜めに進む。
            while (x < n && y < m && a[x] == b[y]) {
                ++x;
                ++y;
            }
            reach[k] = x;
            found = x >= n && y >= m;
        }
    }

    // 終点から、記録をさかのぼって経路を復元する。
    std::vector<Edit> edits;
    std::ptrdiff_t x = n;
    std::ptrdiff_t y = m;
    while (--d >= 0) {
        const auto row = history[static_cast<std::size_t>(d)].begin() + d + 1;
        const std::ptrdiff_t k = x - y;
        const bool insert = d > 0 && from_above(k, d, row);
        const std::ptrdiff_t start_x = d == 0   ? 0
                                       : insert ? row[k + 1]
                                                : row[k - 1] + 1;
        while (x > start_x) {
            edits.push_back({Kind::keep, static_cast<std::size_t>(--x)});
            --y;
        }
        if (d > 0 && insert) {
            edits.push_back({Kind::insert, static_cast<std::size_t>(--y)});
        } else if (d > 0) {
            edits.push_back({Kind::erase, static_cast<std::size_t>(--x)});
        }
    }
    std::ranges::reverse(edits);
    return edits;
}
```

`from_above`は、隣のどちらから来たかを決めます。端の対角線では、片方からしか来られません。

右下に着いたら、道を復元します。各`d`で、進む**前**の記録を`history`に残しておき、同じ`from_above`を使って、どちらから来たかを後ろからたどります。

記録の大きさは、1回につき`2d + 3`個なので、合計は`O(D²)`です。Myersの論文には、記録を持たずに済ませる工夫も書かれていますが［1］、この本では扱いません。

## 27.5 行単位のdiff

行どうしの比較を速くするために、先に、**同じ行には同じ番号**を付けます。以後の比較は、整数の比較1回で済みます。

<!-- file: include/stralgo/diff.hpp -->
```cpp
// 2つのテキストを行単位で比べ、「-」「+」「 」を付けて並べる。
inline std::string diff_lines(std::string_view before, std::string_view after) {
    const std::vector<std::string_view> a = split_lines(before);
    const std::vector<std::string_view> b = split_lines(after);
    // 同じ行に、同じ番号を付ける。行の比較が、整数の比較になる。
    std::unordered_map<std::string_view, std::uint32_t> numbers;
    const auto to_numbers = [&](const std::vector<std::string_view>& lines) {
        std::vector<std::uint32_t> result;
        for (const std::string_view line : lines) {
            const auto next = static_cast<std::uint32_t>(numbers.size());
            result.push_back(numbers.try_emplace(line, next).first->second);
        }
        return result;
    };
    const std::vector<std::uint32_t> a_numbers = to_numbers(a);
    const std::vector<std::uint32_t> b_numbers = to_numbers(b);
    std::string output;
    for (const auto& [kind, index] : myers_diff(a_numbers, b_numbers)) {
        output += kind == Kind::keep ? ' ' : kind == Kind::erase ? '-' : '+';
        output += kind == Kind::insert ? b[index] : a[index];
        if (output.back() != '\n') {
            output += '\n';
        }
    }
    return output;
}
```

`try_emplace`は、キーがなければ加え、あれば何もしません。どちらの場合も、キーの場所を返します。

番号を付けるのに、行の内容をそのままキーに使っています。ハッシュ値だけを比べると、第9章で見た衝突で、違う行を同じとみなすおそれがあるからです。

最後の行に改行がない場合も、違いとして扱います。`git diff`も、この違いを示します。

## 27.6 テストする

最も少ない編集の差分は、1つとは限りません。`abcd`の例では、`b`を動かしても、`c`を動かしても2回です。だから、決まった答えと比べるのではなく、次の2つを確かめます。

1. 差分のとおりに編集すると、本当に`b`になる
2. 編集の回数が、定義のとおりに求めた最小の回数と等しい

`tests/diff_test.cpp`

<!-- file: tests/diff_test.cpp -->
```cpp
// 差分のとおりに編集するとbになることと、編集の数が最小であることを確かめる。
void check(const Sequence& a, const Sequence& b, const std::vector<Edit>& edits) {
    std::size_t i = 0;
    Sequence result;
    std::size_t changes = 0;
    for (const auto& [kind, index] : edits) {
        if (kind == Kind::insert) {
            ASSERT_EQ(index, result.size());
            result.push_back(b[index]);
        } else {
            ASSERT_EQ(index, i++);
            if (kind == Kind::keep) {
                result.push_back(a[index]);
            }
        }
        changes += kind == Kind::keep ? 0 : 1;
    }
    ASSERT_EQ(i, a.size());
    ASSERT_EQ(result, b);
    ASSERT_EQ(changes, a.size() + b.size() - 2 * lcs_length(a, b));
}
```

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| 隣が同じ遠さのとき、選ぶ側を変える | `SmallestEditCount`が見つけた |
| 縦の範囲を確かめずに、斜めに進む | ASanが範囲外の読み取りを報告した |
| 対角線を1つおきではなく、1つずつ進む | ASanが範囲外の読み取りを報告した |
| 横の端に着いただけで、終わりとみなす | ASanが範囲外の読み取りを報告した |
| 進む前の記録を残さない | 見つけた |
| 表の、値の小さいほうを選ぶ | `SmallestEditCount`が見つけた |
| 逆にせずに返す | 見つけた |

## 27.7 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[27-diff.json](../bench/results/27-diff.json)にあります。

1行を1つの番号とみなし、等しい間隔で何行かを別の行に変えました。1行の変更は、削除と挿入の2回の編集になります。行に番号を付ける時間は含みません。

**予想。** 違いが少なければMyersの方法が、違いが多ければLCSの表が有利になるはずです。

1,000行どうしの場合です。単位はマイクロ秒です。

<!-- bench: 27-diff.json us diff/{c}/1000/{r} 1,10,100,1000 lcs,myers -->
| 変えた行の数 | LCSの表 | Myersの方法 |
|---|---|---|
| 1 | 2,290（1.5%） | 6.09（0.9%） |
| 10 | 2,310（1.1%） | 7.44（1.9%） |
| 100 | 2,310（3.7%） | 137（5.7%） |
| 1,000 | 2,350（2.2%） | 13,600（3.1%） |

**事実。** 予想どおりでした。

- LCSの表の時間は、変えた行の数によらず、ほとんど同じだった
- 1行から10行の変更では、Myersの方法が約300倍以上速かった
- 1,000行すべてを変えると、Myersの方法が**約6倍遅く**なった

10万行では、LCSの表は約40 GBになるので、Myersの方法だけを測りました。

<!-- bench: 27-diff.json us diff/{c}/100000/{r} 1,10,100,1000 myers -->
| 変えた行の数 | Myersの方法 |
|---|---|
| 1 | 2,250（5.0%） |
| 10 | 2,190（8.7%） |
| 100 | 2,390（2.8%） |
| 1,000 | 16,500（3.3%） |

**事実。** 100行までの変更なら、時間はほとんど変わりません。10万行を1回読む手間が、大部分を占めるからです。1,000行の変更では、約7倍の時間がかかりました。

## 27.8 いつ使うのか

使うとよいのは、次のような場面です。

- 同じ文書の、少しだけ違う2つの版を比べる
- テストで、期待した出力と実際の出力の違いを示す

向かないのは、次のような場面です。

- ほとんど共通点のない2つを比べる。時間もメモリーも`D²`に比例して増える。前もって違いの上限を決め、超えたら「全体が変わった」と示すほうがよい
- 行の**移動**を知りたい。移動は、削除と挿入として表示される
- 最も読みやすい差分がほしい。編集が最も少ない差分が、人にとって最も分かりやすいとは限らない。波括弧だけの行のように、どこにでもある行がたまたま対応することがある

本番の道具では、`git diff`のような、よく使われているものを使います。自分で作るのは、プログラムの中で差分が必要なときです。

## まとめ

- 差分は、共通する部分を最も多く残す問題と考えられる
- 編集グラフでは、削除が右、挿入が下、共通部分が斜めの道になる
- 編集の少ないほうから順に調べ、対角線ごとに最も遠い場所だけを覚える
- 違いが少ないほど速い。全体が違えば、表を作るより遅い

第5部は、これで終わりです。第6部では、「数字が3つ続き、その後にハイフン」のように、**形**で探す道具、正規表現エンジンを作ります。

## 練習問題

1. **（手で追う）** `ABCA`から`BCB`への差分について、27.3節と同じ表を作ってください。
2. **（手で追う）** `abcd`から`acbd`への、2回の編集による差分を2つ書いてください。
3. **（コードを変える）** `git diff`は、変わった行の前後3行だけを表示し、残りを省きます。`diff_lines`を、そのように変えてください。
4. **（計測して考える）** 2つのファイルの先頭と末尾には、同じ行が続くことがよくあります。先にそれらを取り除いてから`lcs_diff`を呼ぶと、27.7節の表のどの行が、どれだけ速くなるでしょうか。

解答例は[巻末](answers.md#第27章-lcsと差分表示)にあります。

## 参考文献

1. Eugene W. Myers. "An O(ND) Difference Algorithm and Its Variations". *Algorithmica*, 1:251–266, 1986. <https://doi.org/10.1007/BF01840446>
