# 第19章 LCP配列とKasaiのアルゴリズム

文章の中で、2回以上現れる**最も長い部分**はどこでしょうか。コピーして貼り付けた文章や、DNAの繰り返しを探すときの問題です。

すべての2つの位置を比べると、組は約`n²/2`通りあります。100万文字なら、約5,000億通りです。

前章の接尾辞配列を使うと、調べる組を大きく減らせます。よく似た接尾辞は、隣り合うからです。この章では、隣と何文字同じかを並べた**LCP配列**を作ります。

章を終えると、次のことができるようになります。

- LCP配列から、最長の繰り返しを求められる
- 前の答えを使って、文字の比較を`2n`回以下に抑えられる
- その理由を、接尾辞の並び方から説明できる

## 19.1 隣とだけ比べる

2つの文字列に共通する、最も長い接頭辞を、**最長共通接頭辞（longest common prefix、LCP）**と呼びます。`banana`の接尾辞を並べ、1つ上の接尾辞とのLCPの長さを書きます。

| 順位 | 開始位置 | 接尾辞 | 上とのLCP |
|---|---|---|---|
| 0 | 5 | `a` | 0（上がない） |
| 1 | 3 | `ana` | 1 |
| 2 | 1 | `anana` | 3 |
| 3 | 0 | `banana` | 0 |
| 4 | 4 | `na` | 0 |
| 5 | 2 | `nana` | 2 |

最も大きい値は3で、`ana`です。確かに、`banana`には`ana`が2回現れます（1文字重なっています）。

### なぜ隣だけでよいのか

順位が離れた2つの接尾辞のLCPは、**その間にある隣どうしのLCPの最小値**になります。辞書順に並んでいるので、離れた2つが先頭から`k`文字同じなら、間の接尾辞もすべて、同じ`k`文字で始まるからです。

最小値は、隣どうしの値を超えません。だから、最も長い繰り返しは、必ず隣り合う組に現れます。

## 19.2 前の答えを使う

隣どうしを先頭から直接比べると、`aaaa…`のようなテキストで`n²`に比例する手間がかかります。笠井たちが2001年に発表した方法［1］は、この無駄をなくします。

コツは、辞書順ではなく、**テキストでの位置の順**に調べることです。

位置1の`anana`から始めます。1つ上は`ana`で、3文字が同じです。次に、位置2の`nana`を調べます。これは`anana`から先頭の1文字を除いたものです。

`anana`の上には`ana`があり、`a`から始まる3文字が同じでした。両方から先頭の`a`を除くと、`nana`と`na`になります。2文字が同じで、順序も変わりません。つまり、`nana`より小さくて、2文字以上同じ接尾辞が**少なくとも1つある**と分かります。

1つ上の接尾辞は、小さい接尾辞の中で最もよく似ています。だから、`nana`と1つ上とのLCPも、2以上です。その2文字は、比べなくて済みます。

| 位置 | 接尾辞 | 順位 | 1つ上 | 比べずに分かる長さ | LCP |
|---|---|---|---|---|---|
| 0 | `banana` | 3 | `anana` | 0 | 0 |
| 1 | `anana` | 2 | `ana` | 0 | 3 |
| 2 | `nana` | 5 | `na` | 2 | 2 |
| 3 | `ana` | 1 | `a` | 1 | 1 |
| 4 | `na` | 4 | `banana` | 0 | 0 |
| 5 | `a` | 0 | なし | — | — |

> **減るとしても1文字だけ。** 位置`i`のLCPが`h`なら、位置`i+1`のLCPは`h-1`以上である。

## 19.3 コード

`include/stralgo/lcp_array.hpp`

<!-- file: include/stralgo/lcp_array.hpp -->
```cpp
// lcp[i]は、sa[i-1]とsa[i]から始まる接尾辞の、共通の接頭辞の長さ。lcp[0]は0。
template <class OnCompare = IgnoreCompare>
std::vector<std::uint32_t> build(std::string_view text,
                                 std::span<const std::uint32_t> sa,
                                 OnCompare on_compare = {}) {
    const std::size_t n = text.size();
    std::vector<std::uint32_t> rank(n);
    for (std::size_t i = 0; i < n; ++i) {
        rank[sa[i]] = static_cast<std::uint32_t>(i);
    }
    std::vector<std::uint32_t> lcp(n);
    std::size_t length = 0;
    // 接尾辞を、辞書順ではなく、テキストでの位置の順に調べる。
    for (std::size_t i = 0; i < n; ++i) {
        if (rank[i] == 0) {
            continue;  // 前の接尾辞がない。このとき、lengthは必ず0。
        }
        const std::size_t j = sa[rank[i] - 1];
        while (i + length < n && j + length < n) {
            on_compare(i + length, j + length);
            if (text[i + length] != text[j + length]) {
                break;
            }
            ++length;
        }
        lcp[rank[i]] = static_cast<std::uint32_t>(length);
        // 次の接尾辞では、共通部分が減るとしても1文字だけ。
        if (length > 0) {
            --length;
        }
    }
    return lcp;
}
```

`rank`は、接尾辞配列の逆の表です。位置から順位を引きます。

順位が0の接尾辞には、1つ上がありません。このとき、`length`は必ず0になっています。もし1以上なら、19.2節の理由から、より小さい接尾辞があるはずで、順位が0であることと矛盾するからです。

**比較の回数。** 調べている場所`i + length`に注目します。一致するたびに、右へ1つ進みます。次の位置へ移るときは、`i`が1増え、`length`が1減るので、変わりません。つまり、**左へ戻ることがありません**。だから、一致は最大で`n`回です。不一致は、位置ごとに1回までです。合わせて**`2n`回以下**です。

LCP配列ができれば、最も長い繰り返しは、最大値を探すだけです。

<!-- file: include/stralgo/lcp_array.hpp -->
```cpp
// 2回以上現れる部分文字列のうち、最も長いものを返す。重なっていてもよい。
inline std::string_view longest_repeated(std::string_view text,
                                         std::span<const std::uint32_t> sa,
                                         std::span<const std::uint32_t> lcp) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < lcp.size(); ++i) {
        if (lcp[i] > lcp[best]) {
            best = i;
        }
    }
    return text.empty() ? text : text.substr(sa[best], lcp[best]);
}
```

## 19.4 テストする

正解役は、隣り合う接尾辞を先頭から直接比べる方法です。比較の回数も確かめます。

`tests/lcp_array_test.cpp`

<!-- file: tests/lcp_array_test.cpp -->
```cpp
// 比較の回数は、どんな入力でも文字数の2倍以下。
TEST(LcpArray, ComparesAtMostTwicePerCharacter) {
    std::mt19937 engine(20261229);
    for (const std::string& text :
         {std::string(2000, 'a'), random_text(engine, 2000, "ab")}) {
        const auto sa = suffix_array::build_naive(text);
        std::size_t compares = 0;
        lcp_array::build(text, sa, [&](std::size_t, std::size_t) { ++compares; });
        EXPECT_LE(compares, 2 * text.size());
    }
}
```

コードを5通りに壊すと、すべて見つかりました。

| 壊し方 | 気づいたテスト |
|---|---|
| 長さを1減らさない | `Banana`、`MatchesNaive` |
| 長さを毎回0に戻す | `ComparesAtMostTwicePerCharacter`だけ |
| 長さを2減らす | `ComparesAtMostTwicePerCharacter`だけ |
| 片方の範囲を確かめない | `MatchesNaive` |
| 1つ隣に書き込む | `Banana`、`MatchesNaive` |

2番目と3番目は、**答えが正しいまま、遅くなるだけ**の間違いです。回数のテストだけが気づきました。

最初に書いたコードには、順位が0のときに`length = 0`とする行がありました。その行を消しても、テストが1つも失敗しませんでした。理由を考えると、19.3節のとおり、もともと必ず0だと分かったので、行を消しました。壊しても気づけない場所は、テストの不足か、**不要なコード**のどちらかです。

## 19.5 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[19-lcp-array.json](../bench/results/19-lcp-array.json)にあります。

接尾辞配列を作る時間は含みません。単位はミリ秒です。右の2列は、時間ではなく文字数です。

<!-- bench: 19-lcp-array.json ms lcp_build/{c}/{r} english/1048576,japanese/1048576,dna/1048576,random4/1048576,periodic_miss/16384,periodic_miss/65536 direct,kasai,kasai@average,kasai@longest -->
| テキスト | 直接比べる | Kasai | LCPの平均 | LCPの最大 |
|---|---|---|---|---|
| 英文、1 MiB | 63.6（2.1%） | 6.96（0.9%） | 158 | 422 |
| 日本語文、1 MiB | 75.6（1.0%） | 7.08（3.6%） | 195 | 519 |
| DNA、1 MiB | 16.6（1.8%） | 13.7（3.9%） | 13.0 | 184 |
| 4種類のランダム、1 MiB | 12.5（1.3%） | 14.7（5.7%） | 9.20 | 20.0 |
| `a`だけ、16 KiB | 40.4（2.7%） | 0.0263（15.4%） | 8,190 | 16,400 |
| `a`だけ、64 KiB | 645（0.4%） | 0.121（26.3%） | 32,800 | 65,500 |

**事実。**

- `a`だけの64 KiBでは、Kasaiのアルゴリズムが約5,000倍速かった。長さを4倍にすると、直接比べる方法の時間は約16倍になった
- 1 MiBの英文と日本語文でも、約9倍から約11倍速かった。同じ16文を並べ替えて作ったテキストなので、LCPの平均が150文字を超えるためである
- DNAとランダムなテキストでは、差は2倍未満だった。LCPの平均が13文字以下で、直接比べても手間が少ないためである

`a`だけのテキストのKasaiのアルゴリズムは、変動係数が15%を超えています。約5,000倍という値は、目安と考えてください。

実際の英文では、これほど長い繰り返しは現れにくいはずです。**推測**ですが、差はもっと小さくなるでしょう。実際の文章での値は**未計測**です。

## 19.6 いつ使うのか

使うとよいのは、次のような場面です。

- 最も長い繰り返しや、異なる部分文字列の数を求める（練習問題2）
- すでに接尾辞配列を持っている。Kasaiのアルゴリズムは短く、最悪でも`O(n)`で終わる

向かないのは、次のような場面です。

- パターンを探すだけ。第18章の二分探索に、LCP配列は要らない
- メモリーに余裕がない。順位とLCPで、1文字あたり8バイトを追加で使う
- 1つの場所だけの繰り返しを調べる。第7章のZ配列で足りる

## まとめ

- LCP配列は、辞書順で隣り合う接尾辞の、共通する長さを並べたもの
- 最も長い繰り返しは、必ず隣り合う組に現れる
- 位置の順に調べると、共通する長さは1文字しか減らない。だから、全体の比較は`2n`回以下で済む

接尾辞配列からLCP配列を作るのは、`O(n)`でした。では、**接尾辞配列そのもの**も`O(n)`で作れるでしょうか。次の第20章と第21章で、2段階に分けて作ります。

## 練習問題

1. **（手で追う）** `abab`のLCP配列を、19.2節と同じ表を作って求めてください。
2. **（コードを変える）** 文字列に含まれる、異なる部分文字列の数を求めてください。`aa`なら、`a`と`aa`の2つです。部分文字列は、必ずどれかの接尾辞の接頭辞であることを使います。
3. **（コードを変える）** 3回以上現れる部分文字列のうち、最も長いものを求めるには、LCP配列をどう使えばよいでしょうか。
4. **（計測して考える）** 自分で書いた文章をいくつかつなげ、LCPの平均と、2つの方法の時間を測ってください。この章の英文と、どう違うでしょうか。

解答例は[巻末](answers.md#第19章-lcp配列とkasaiのアルゴリズム)にあります。

## 参考文献

1. Toru Kasai, Gunho Lee, Hiroki Arimura, Setsuo Arikawa, Kunsoo Park. "Linear-Time Longest-Common-Prefix Computation in Suffix Arrays and Its Applications". *Combinatorial Pattern Matching (CPM 2001)*, Lecture Notes in Computer Science, 181–192, 2001. <https://doi.org/10.1007/3-540-48194-X_17>
