# 第34章 minigrepを計測して速くする

前章の`minigrep`は、正しく動きます。それでは、速いでしょうか。どこを直せば、もっと速くなるでしょうか。

この本では、検索のアルゴリズムをたくさん学んできました。つい、「検索の部分を、もっと工夫しよう」と考えたくなります。その前に、計測します。

章を終えると、次のことができるようになります。

- 全体を部分に分けて測り、最も時間のかかる場所を見つけられる
- 効果のない改善を、数字を見てやめられる
- 1行ずつ調べる処理を、まとめて調べる処理に変えられる

## 34.1 どこに時間がかかっているか

16 MiB、約26万行の英文から、行番号を付けて探します。**最初の版**は、次の3つの部分からできていました。

1. **読む**：`std::istreambuf_iterator`で、ファイルの全部を`std::string`に入れる
2. **探す**：1行ずつ取り出して、エンジンに渡す（前章の`grep_by_line`）
3. **書く**：`std::format_to`で行番号を付けて、出力を作る

どこにも現れない`midnight`を探すと、書く部分はほとんど動きません。読む部分と探す部分を、別々に測ります。

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[34-minigrep-performance.json](../bench/results/34-minigrep-performance.json)にあります。

単位はミリ秒です。

<!-- bench: 34-minigrep-performance.json ms minigrep/{r} read/iterator,search/line/rare,total/first/rare x -->
| 部分 | 時間 |
|---|---|
| 読む | 87.2（2.1%） |
| 探す | 5.56（6.1%） |
| 全体 | 94.8（2.2%） |

**事実。** 全体の約9割が、**読む部分**でした。探す部分は、1割にも届きません。

仮に、探す時間を0にできたとしても、全体は1割も速くなりません。逆に、読む部分を半分にできれば、全体はほぼ半分になります。**最も時間のかかる部分から直す**のは、このためです。

## 34.2 読む部分を直す

`istreambuf_iterator`は、1文字ずつ取り出します。まとめて読むように変えます。

`apps/minigrep/run.hpp`

<!-- file: apps/minigrep/run.hpp -->
```cpp
// 入力を、最後まで読む。
inline std::string read_all(std::istream& in) {
    std::string text;
    constexpr std::size_t block = 1 << 16;
    std::size_t size = 0;
    do {
        text.resize(size + block);
        in.read(text.data() + size, block);
        size += static_cast<std::size_t>(in.gcount());
    } while (in);
    text.resize(size);
    return text;
}
```

`gcount()`は、直前の`read`で実際に読めたバイト数です。最後の回は、64 KiBに満たないので、余った分を切り詰めます。標準入力のように、大きさが前もって分からない入力にも使えます。

さらに2つの案を試しました。

- **案A**：`resize`は、増やした部分を0で埋める。すぐに上書きするのだから無駄である。C++23の`std::string::resize_and_overwrite`なら、埋めずに書ける［1］
- **案B**：先にファイルの大きさを調べ、1回で読む。文字列が大きくなるたびの、引っ越しがなくなる

<!-- bench: 34-minigrep-performance.json ms minigrep/read/{r} iterator,block,overwrite,size x -->
| 読み方 | 時間 |
|---|---|
| 1文字ずつ（最初の版） | 87.2（2.1%） |
| 64 KiBずつ | 21.8（5.5%） |
| 案A：0で埋めない | 21.6（4.5%） |
| 案B：1回で読む | 14.8（4.0%） |

**事実。**

- 64 KiBずつ読むと、約4倍速くなった
- 案Aは、時間が変わらなかった
- 案Bの差は、2倍未満だった

案Aは、理屈のうえでは無駄を省いています。それでも、測ってみると効果がありませんでした。コードが分かりにくくなるだけなので、**採用しません**。案Bは少し速そうですが、この本では2倍未満の差を「速い」とみなさないことにしています。標準入力には使えず、別の処理も必要になるので、これも見送りました。

思いついた改善が効かないのは、珍しいことではありません。計測の値うちは、**やめる理由**が手に入ることにもあります。

## 34.3 探す部分を直す

次は、探す部分です。1行ずつ調べる方法は、約26万回、改行を探し、約26万回、エンジンを呼びます。ほとんどの行は一致しないのに、です。

順序を逆にします。**先に、全体から探す。見つかったら、その行を取り出す。** 見つからない部分では、行に分ける必要がありません。第11章で見たように、標準の`find`は、長いテキストを一度に渡すほど力を発揮します。

`apps/minigrep/fast_grep.hpp`

<!-- file: apps/minigrep/fast_grep.hpp -->
```cpp
// 候補のある行だけを調べる。結果はgrep_by_lineと同じ。
template <class Visit>
void grep_by_match(std::string_view text, const Prefilter& prefilter, Matcher& matcher,
                   Visit visit) {
    std::size_t number = 1;
    for (std::size_t at = 0; at < text.size(); ++number) {
        const std::size_t found = prefilter.find(text, at);
        if (found == std::string_view::npos) {
            return;
        }
        // 候補を含む行の始まりまで戻る。atは行の始まりなので、それより前には戻らない。
        const std::size_t begin = found == at ? at : text.rfind('\n', found - 1) + 1;
        number += std::ranges::count(text.substr(at, begin - at), '\n');
        const Line line = line_at(text, begin);
        if (matches(matcher, line.text)) {
            visit(number, line.text);
        }
        at = line.next;
    }
}
```

`Prefilter`は、「一致する行が**あるかもしれない**位置」を返します。固定文字列なら、その文字列が現れる位置です。見つかった位置から、行の始まりまで戻り、行を取り出します。

行番号は、飛ばした部分の改行を数えて求めます。1行ずつ数える必要はありません。

候補の行は、最後にもう一度、エンジンで確かめます。候補を見つける部品が満たすべき条件は、1つだけになります。

> **見落としてはならない。余分に見つけるのは構わない。**

第9章のRabin-Karp法で、ハッシュ値が一致してから文字を比べたのと、同じ考えです。

## 34.4 正規表現から、必ず現れる文字列を取り出す

この条件のおかげで、正規表現にも同じ方法が使えます。

`[A-Z][a-z]+ing#`に一致するテキストには、どんな場合でも`ing#`が**必ず含まれます**。`ing#`のない行は、DFAで調べるまでもありません。`\d\d\d-\d\d\d\d`なら、`-`が必ず含まれます。

必ず現れる文字列は、第28章の構文木から取り出せます。

<!-- file: apps/minigrep/fast_grep.hpp -->
```cpp
// 一致するテキストに、必ず含まれる文字列を返す。分からなければ、空にする。
inline std::string required_literal(const regex::Node& node) {
    if (const auto c = single_byte(node)) {
        return std::string(1, *c);
    }
    if (node.kind == regex::Kind::plus) {
        return required_literal(node.children[0]);
    }
    if (node.kind != regex::Kind::concat) {
        return "";
    }
    std::string best;
    std::string run;  // 決まった1文字が続いている部分。
    for (const regex::Node& child : node.children) {
        const auto c = single_byte(child);
        run = c ? run + *c : required_literal(child);
        if (run.size() > best.size()) {
            best = run;
        }
        if (!c) {
            run.clear();
        }
    }
    return best;
}
```

- 決まった1文字が続いている部分をつなげ、最も長いものを選ぶ
- `*`、`?`、`|`の中は、現れないかもしれないので使わない
- `+`の中は、少なくとも1回は現れるので使える

分からなければ、空の文字列を返します。空の文字列は、どの位置でも見つかるので、すべての行が候補になります。遅くはなりますが、間違いにはなりません。

## 34.5 探す部分の結果

検索だけの時間です。単位はミリ秒です。

<!-- bench: 34-minigrep-performance.json ms minigrep/search/{c}/{r} rare,common,many,regex_literal,regex_class line,match -->
| パターン（一致した行） | 1行ずつ | まとめて |
|---|---|---|
| `midnight`（0行） | 5.56（6.1%） | 1.43（5.2%） |
| `the`（約25万行） | 6.77（2.7%） | 10.9（3.3%） |
| 3つの言葉（0行） | 22.6（1.6%） | 24.0（1.3%） |
| `[A-Z][a-z]+ing#`（0行） | 28.3（0.6%） | 1.75（9.4%） |
| `\d\d\d-\d\d\d\d`（0行） | 28.3（1.6%） | 0.268（6.3%） |

**事実。**

- 一致しない固定文字列は、約4倍速くなった
- 必ず現れる文字列を取り出せた正規表現は、約16倍と約100倍速くなった
- 3つの言葉を探すAho-Corasick法では、変わらなかった
- **約95%の行に一致する`the`では、時間が約1.6倍に増えた**（2倍未満なので、遅くなったとは断定しない）

正規表現では、DFAがほとんど動かなくなりました。`-`は、この英文に一度も現れないので、`find`が最後まで一気に進めます。

Aho-Corasick法が変わらないのは、どちらの方法でも、すべての文字を表で引くからです。行に分ける手間は、全体から見れば小さかったのです。

`the`では、飛ばせる行がほとんどありません。候補を見つけ、行の始まりまで戻り、改行を数え、もう一度確かめる、という手間だけが増えました。**一致が少ないと考えて作った速い方法は、一致が多いと裏目に出ます**。それでも採用したのは、探し物は少ししか見つからないのが普通で、裏目に出ても、増える時間が全体の中では小さいからです。

## 34.6 書く部分を直す

`the`は、約25万行に一致するので、同じ数の行番号を書きます。`std::format_to`を、数値を文字に変えるだけの`std::to_chars`に替えました［2］。

<!-- file: apps/minigrep/run.hpp -->
```cpp
// 行番号を加える。std::formatより速いstd::to_charsを使う。
inline void append_number(std::string& output, std::size_t number) {
    char digits[20];
    const auto [end, error] = std::to_chars(digits, digits + 20, number);
    output.append(digits, end);
    output += ':';
}
```

<!-- bench: 34-minigrep-performance.json ms minigrep/number/{r} format,to_chars x -->
| 25万個の行番号 | 時間 |
|---|---|
| `std::format_to` | 9.89（1.0%） |
| `std::to_chars` | 3.07（3.7%） |

**事実。** 約3倍速くなりました。書式の指定を読み取る手間がなくなるからです。1個あたりでは、数十ナノ秒の差です。大量に繰り返す場所でなければ、読みやすい`std::format`のほうがよいでしょう。

### テスト

速い方法の正解役は、前章の`grep_by_line`と、独立に書いた単純な方法の両方です。必ず現れる文字列の取り出しは、小さい例でも確かめます。

`tests/minigrep_test.cpp`

<!-- file: tests/minigrep_test.cpp -->
```cpp
TEST(MinigrepPrefilter, RequiredLiteral) {
    const auto literal = [](std::string_view pattern) {
        return minigrep::required_literal(regex::parse(pattern).value());
    };
    EXPECT_EQ(literal("[A-Z][a-z]+ing#"), "ing#");
    EXPECT_EQ(literal("ab.cde.f"), "cde");
    EXPECT_EQ(literal("ab(cde)+f"), "cde");
    EXPECT_EQ(literal("abc*d"), "ab");
    EXPECT_EQ(literal("abc?d"), "ab");
    EXPECT_EQ(literal("abc|abd"), "");
    EXPECT_EQ(literal("\\d+"), "");
}
```

速い方法を7通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| 飛ばした部分の改行を数えない | 行番号が違う |
| 行の始まりを、1文字ずれた場所から探す | 空の行で間違える |
| 候補を、エンジンで確かめない | 余分な行が出る |
| `*`の中も、必ず現れるとみなす | 行を見落とす |
| 決まった文字の間に別のものが入っても、続いているとみなす | `RequiredLiteral`だけが見つけた |
| パターンが2つのとき、1つしか探さない | 行を見落とす |
| Aho-Corasick法で、いつも先頭から探す | 終わらなくなった |

## 34.7 全体の結果

ファイルを開いてから、表示する内容を作り終えるまでの時間です。単位はミリ秒です。

<!-- bench: 34-minigrep-performance.json ms minigrep/total/{c}/{r} rare,common,many,regex_literal,regex_class first,final -->
| パターン（一致した行） | 最初の版 | 改善した版 |
|---|---|---|
| `midnight`（0行） | 94.8（2.2%） | 25.3（6.2%） |
| `the`（約25万行） | 112（1.2%） | 46.9（6.0%） |
| 3つの言葉（0行） | 110（2.0%） | 47.2（1.8%） |
| `[A-Z][a-z]+ing#`（0行） | 117（2.8%） | 24.5（7.8%） |
| `\d\d\d-\d\d\d\d`（0行） | 116（1.2%） | 24.2（8.1%） |

**事実。** 約2.3倍から約5倍速くなりました。

改善した版で`midnight`を探す約25ミリ秒のうち、約22ミリ秒は、まだ**読む部分**です。探す部分は、約1.4ミリ秒しかありません。検索のアルゴリズムをこれ以上工夫しても、この使い方では、違いは分からないでしょう。

次に試すなら、ファイルをメモリーに対応付ける方法（メモリーマップ）や、複数のファイルを並列に調べる方法です。どちらも**未計測**です。

### この計測で分からないこと

- ファイルは、直前に書いたものなので、OSのキャッシュに載っている。**ディスクから初めて読む時間**は、含まれていない
- 画面に表示する時間、プログラムの起動の時間は、含まれていない
- `grep`や`findstr`、ripgrepとは比べていない

## 34.8 速くする手順

この章で行ったことは、ほかのプログラムにも使えます。

1. **目標にする入力を決める。** 一致が少ない場合と多い場合の両方を用意する
2. **部分に分けて測る。** 最も大きい部分から手を付ける
3. **正解役を残す。** 遅くて単純な方法と、結果を比べ続ける
4. **1つずつ変えて、測り直す。** 効果がなければ、元に戻す
5. **裏目に出る入力を探す。** 見つけたら、受け入れられるかを判断する
6. **残りが別の部分に移ったら、やめる。**

使わないほうがよい場面もあります。1日に1回、小さなファイルを調べるだけなら、最初の版で十分です。速くするためのコードも、読み、テストし、直し続けなければなりません。

## まとめ

- 思い込みでは、検索を直すところだった。遅かったのは、読む部分だった
- 効果のない改善は、計測で見分けて、取り入れない
- 先に全体から候補を探し、候補の行だけを確かめる。候補は、見落とさなければよい
- 正規表現からも、必ず現れる文字列を取り出せる
- 速い方法には、裏目に出る入力がある

## 34.9 本の終わりに

1文字ずつ比べる素朴な検索から始めて、行の中の文字列を探すコマンドまで来ました。途中で作ったものの多くは、`minigrep`には使っていません。KMP法も、接尾辞配列も、編集距離も、別の問題のための道具です。

どの道具にも、向く場面と、向かない場面がありました。新しい問題に出会ったら、次の順に考えてみてください。

1. テキストは、何度も調べるのか、1回だけか。何度もなら、索引を作る
2. 探すものは、決まった文字列か、形か、似たものか
3. 標準ライブラリで足りないか。まず`find`で書いて、測る
4. 最悪の場合の入力を、誰かが送ってこないか

そして、遅くて単純で、確かに正しいコードを、最初に書いてください。速いコードが正しいことを、それが教えてくれます。

## 練習問題

1. **（手で追う）** `ab+cd?e`、`(foo|bar)baz`、`a.b.c`、`(abc)?`から取り出せる、必ず現れる文字列を答えてください。
2. **（考える）** `foo|foobar`には、必ず`foo`が含まれます。しかし、`required_literal`は空を返します。選択からも取り出すには、どうすればよいでしょうか。
3. **（考える）** `the`のように一致が多いとき、途中で`grep_by_line`に切り替えるには、何を見て判断すればよいでしょうか。
4. **（計測する）** 自分のパソコンにある大きなテキストファイルを、`--simple`を付けた場合と付けない場合で調べてください。PowerShellの`Measure-Command`で時間を測り、この章の結果と比べてください。

解答例は[巻末](answers.md#第34章-minigrepを計測して速くする)にあります。

## 参考文献

1. cppreference.com. "std::basic_string::resize_and_overwrite". <https://en.cppreference.com/w/cpp/string/basic_string/resize_and_overwrite>
2. cppreference.com. "std::to_chars". <https://en.cppreference.com/w/cpp/utility/to_chars>
