# 練習問題の解答例

ファイルパスを添えたコードは`tests/answers/`にあり、テストと一緒にビルドしています。ビルドの設定を変える解答は、プロジェクトの複製で動かして確かめました。

## 第1章 開発環境を作り、最初のテストを通す

### 1. 入る版を求める

1.17.0が入ります。`builtin-baseline`が決めるのは下限ですが、`overrides`はほかの条件より優先され、使う版をちょうど1つに決めるからです。下限より古い版も指定できます。

### 2. `__cplusplus`を確かめる

```cpp
TEST(Environment, CplusplusMacroIsCpp23) {
    EXPECT_EQ(__cplusplus, 202302L);
}
```

このままでは、値が199711なので失敗します。`CMakeLists.txt`の`add_compile_options`に`/Zc:__cplusplus`を加えると、202302になります。

### 3. 範囲内を読む

`asan`でのテストは失敗し、`failed to die`と表示されます。位置7は配列の最後の要素なので、正しい読み取りです。プログラムは止まらず、「異常終了するはず」という期待が外れます。

成功することだけでなく、正しいコードを誤って報告しないことも確かめられました。

### 4. 2回目の準備が速い理由

vcpkgは、ビルドしたライブラリをプロジェクトの外にも保存しています。これを**バイナリキャッシュ（binary cache）**と呼びます。`out/debug`を消しても、保存したものを取り出せば済むので、ライブラリをビルドし直しません。

コンパイラーを更新したときなど、条件が変わると、ビルドし直します。時間はPCによって違うため、ここには載せません。

## 第2章 GoogleTestで文字列処理をテストする

### 1. バグを手で追う

| `start` | 比べること | `matched` | 次の動き |
|---:|---|---:|---|
| 0 | `abab`まで一致、`a`と`b` × | 4 | 4つ進む |
| 4 | 残り3文字で、パターンより短い | – | 終わり |

何も見つからずに終わります。正解は位置2です。一致した`abab`の途中から、正しい一致が始まっていました。

### 2. 重ならない検索

`tests/answers/googletest_answers_test.cpp`

<!-- file: tests/answers/googletest_answers_test.cpp -->
```cpp
// 間違い：一致した後、パターンの長さだけ進む。
Positions find_all_without_overlap(std::string_view text, std::string_view pattern) {
    Positions positions;
    for (std::size_t at = text.find(pattern); at != std::string_view::npos;
         at = text.find(pattern, at + std::max<std::size_t>(pattern.size(), 1))) {
        positions.push_back(at);
    }
    return positions;
}

TEST(GoogleTestAnswers, SkippingByHand) {
    EXPECT_EQ(expected_positions("abababb", "ababb"), (Positions{2}));
    EXPECT_EQ(find_all_skipping("abababb", "ababb"), Positions{});
}
```

失敗するのは、次の4件です。

- `OverlappingMatches`
- `NulAndHighBytes`（`"もも"`などの一致が重なるため）
- `AllShortBinaryStrings`
- `RandomInputsMatchReference`

`"abcxabc"`のように一致が重ならない例だけなら、すべて通ってしまいます。なお、文字列の置換では、重ならない一致のほうが使いやすいことがあります。この関数は、この本の約束に合わないだけです。

### 3. 逆順にして確かめる

元の位置を`p`とすると、逆順での位置は`text.size() - pattern.size() - p`になります。並び順も逆になります。

<!-- file: tests/answers/googletest_answers_test.cpp -->
```cpp
// 逆順にしたテキストから逆順にしたパターンを探し、位置を元の向きに直す。
Positions find_all_reversed(std::string_view text, std::string_view pattern) {
    const std::string reversed_text(text.rbegin(), text.rend());
    const std::string reversed_pattern(pattern.rbegin(), pattern.rend());
    Positions positions = naive::find_all(reversed_text, reversed_pattern);
    for (std::size_t& position : positions) {
        position = text.size() - pattern.size() - position;
    }
    std::ranges::reverse(positions);
    return positions;
}

TEST(GoogleTestAnswers, ReversingBothKeepsMatches) {
    std::mt19937 engine(20261229);
    for (int trial = 0; trial < 1000; ++trial) {
        const std::string text = random_text(engine, random_size(engine, 40), "ab");
        const std::string pattern = random_text(engine, random_size(engine, 6), "ab");
        ASSERT_EQ(naive::find_all(text, pattern), find_all_reversed(text, pattern))
            << "text=" << text << " pattern=" << pattern;
    }
}
```

正解を知らなくても、入力を変えたときの結果の関係は確かめられます。このような方法を**メタモルフィックテスト（metamorphic testing）**と呼びます。ただし、いつも空の結果を返す関数でも、この性質を満たします。これだけに頼らず、答えが分かっている例と組み合わせてください。

### 4. パターンをテキストから切り出す

<!-- file: tests/answers/googletest_answers_test.cpp -->
```cpp
// パターンをテキストから切り出し、必ず一致するようにする。
int count_detected_with_cut_pattern(std::string_view alphabet) {
    std::mt19937 engine(20261229);
    int detected = 0;
    for (int trial = 0; trial < 3000; ++trial) {
        const std::string text = random_text(engine, 60, alphabet);
        const std::size_t start = random_size(engine, 50);
        const std::string pattern = text.substr(start, random_size(engine, 10));
        detected +=
            find_all_skipping(text, pattern) != expected_positions(text, pattern);
    }
    return detected;
}
```

長さ60のテキストを3000個使って数えた結果です。

| 使う文字 | バグが現れた組 |
|---|---:|
| `a`、`b` | 734 |
| `a`、`b`、`c` | 264 |
| `a`から`z` | 3 |

2種類と3種類では、2.6節より大きく増えました。2.6節ではテキストの長さも乱数で決めていたので、増えた理由のすべてが切り出しにあるとは言えません。

一方、26種類では、必ず一致があるのに3組しか見つかりません。このバグに必要なのは一致そのものではなく、惜しい不一致と繰り返しだからです。目的のバグが現れる条件を考えて、入力を選ぶことが大切です。

## 第3章 Google Benchmarkで正しく測る

### 1. 代表値を求める

- 平均値：合計144を9で割り、16マイクロ秒
- 中央値：小さい順に並べると10、10、10、10、10、11、11、12、60なので、5番目の10マイクロ秒
- 変動係数：差の2乗の合計は2182。8で割って平方根を取ると、標準偏差は約16.5マイクロ秒。平均値16で割り、約103%

たった1つの60が、平均値を1.6倍にしました。変動係数が100%を超えているので、この計測は安定していません。原因を調べて測り直します。

### 2. 準備の時間を除く

`bench/measurement_bench.cpp`

<!-- file: bench/measurement_bench.cpp -->
```cpp
void count_with_pause(benchmark::State& state) {
    for (auto _ : state) {
        state.PauseTiming();
        const std::string text = english_text(static_cast<std::size_t>(state.range(0)));
        state.ResumeTiming();
        std::size_t count = count_char(text, 'e');
        benchmark::DoNotOptimize(count);
    }
}
```

テキストが64 KiBのとき、単位はマイクロ秒です。

<!-- bench: 03-benchmark.json us measure/{r}/{c} kept,with_setup,with_pause 65536 -->
| 計測 | 時間 |
|---|---|
| 数えるだけ | 13.7（2.3%） |
| 入力を作る時間も含む | 29.7（45.6%） |
| 時計を止めて入力を作る | 14.0（1.9%） |

ほぼ、数えるだけの時間に戻りました。ところが、64バイトでは違います。単位はナノ秒です。

<!-- bench: 03-benchmark.json ns measure/{r}/{c} kept_short,with_pause 64 -->
| 計測 | 時間 |
|---|---|
| 数えるだけ | 17.1（5.2%） |
| 時計を止めて入力を作る | 135（1.9%） |

時計を止めたり動かしたりする操作にも、時間がかかります。短い処理では、その時間のほうが長くなってしまいました。できるだけ、準備はループの外に出してください。

### 3. 1%の差

改善したとは言えません。差の1%が、ばらつきの3%より小さいからです。改善していないとも言えず、「この計測では分からない」が正しい答えです。

確かめるには、次のことをします。

- ほかのプログラムを止め、繰り返す回数を増やして、ばらつきを減らす
- 何度か測り直し、毎回同じ向きの差が出るか調べる
- 同じ実装を2つの名前で測り、差がどのくらい出るか調べる
- 入力を変えても成り立つか調べる

### 4. キャッシュの大きさと比べる

結果はPCによって違います。執筆に使ったPCでは、4 MiBから下がり始め、64 MiBで約4分の1になって落ち着きました。それぞれ、2番目のキャッシュ（1280 KiB）と3番目のキャッシュ（30 MiB）を超えた最初の長さです。

キャッシュの境目と、下がる長さがぴったり一致しなくても、間違いとは限りません。キャッシュには、ほかのデータも入ります。また、CPUは次に読みそうなデータを先回りして取り寄せるので、影響がなだらかに現れることもあります。

## 第4章 C++の文字列の中身

### 1. `é`のバイト

| バイト | ビット | `char`としての値 | 0から255としての値 |
|---|---|---:|---:|
| `C3` | `1100 0011` | -61 | 195 |
| `A9` | `1010 1001` | -87 | 169 |

どちらも最も左のビットが1なので、`char`では負になります。195 - 256 = -61、169 - 256 = -87です。

### 2. ヒープを使わない文字数

MSVCでは15バイトまでです。`あ`は3バイトなので5文字まで、`😀`は4バイトなので3文字までです。4文字の`😀`は16バイトになり、ヒープを使います。

### 3. コードポイントを数える

2バイト目以降は、0x80から0xBFまでの値です。ビットで見ると、必ず`10`で始まります。それ以外のバイトを数えれば、先頭のバイトの数、つまりコードポイントの数になります。

`tests/answers/string_answers_test.cpp`

<!-- file: tests/answers/string_answers_test.cpp -->
```cpp
// 正しいUTF-8の文字列に含まれる、コードポイントの数を返す。
std::size_t count_code_points(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        const bool continuation = (to_index(c) & 0b1100'0000) == 0b1000'0000;
        if (!continuation) {
            ++count;
        }
    }
    return count;
}
```

`か`に結合用の濁点を続けた`が`では、1ではなく2になります。人が見る文字数とは違うことに注意してください。また、この関数は、入力が正しいUTF-8であることを前提にしています。確かめる方法は第31章で扱います。

### 4. 寿命の切れる`trim`

引数の`text`は値渡しなので、関数の中にコピーが作られます。戻り値は、そのコピーの一部を指します。関数が終わるとコピーは消えるので、呼び出し側が受け取るのは、寿命の切れた`std::string_view`です。

引数を`std::string_view`にすれば、呼び出し側の文字列を直接指します。

<!-- file: tests/answers/string_answers_test.cpp -->
```cpp
// 呼び出し側の文字列を参照したまま、前後の空白を除く。
std::string_view trim(std::string_view text) {
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
}
```

ただし、`trim(std::string("  a  "))`のように一時的な文字列を渡し、結果を変数に保存すると、同じ問題が起きます。結果を長く使うなら、`std::string`にコピーしてください。

### 5. `あ`を5文字と6文字

5文字は15バイト、6文字は18バイトです。4.2節の表からは、5文字は15文字の`x`と同じくらい、6文字は16文字や32文字の`x`と同じくらいになると予想できます。時間を決めるのは文字の種類ではなく、バイト数だからです。

時間は**未計測**です。自分のPCで確かめてください。

## 第5章 素朴な検索と、その最悪ケース

### 1. 比較の回数を手で数える

| 開始位置 | 比べる部分 | 回数 |
|---:|---|---:|
| 0 | `ababa`と`ababb`。5文字目で不一致 | 5 |
| 1 | `b`と`a`。1文字目で不一致 | 1 |
| 2 | `ababa`と`ababb`。5文字目で不一致 | 5 |
| 3 | `b`と`a`。1文字目で不一致 | 1 |

合計は12回です。

### 2. 最も手間のかかる長さ

`n - m + 1`と`m`は、足すといつも101です。足した値が決まっている2つの数の積は、2つが近いほど大きくなります。だから50と51、つまりパターンの長さが50か51のとき最大で、2550回です。

### 3. 末尾から比べる

`tests/answers/naive_answers_test.cpp`

<!-- file: tests/answers/naive_answers_test.cpp -->
```cpp
// パターンの末尾から先頭へ向かって比べたときの、比較の回数を返す。
std::size_t count_comparisons_from_right(std::string_view text,
                                         std::string_view pattern) {
    std::size_t comparisons = 0;
    for (std::size_t start = 0; start + pattern.size() <= text.size(); ++start) {
        for (std::size_t i = pattern.size(); i > 0; --i) {
            ++comparisons;
            if (text[start + i - 1] != pattern[i - 1]) {
                break;
            }
        }
    }
    return comparisons;
}
```

長さ1000の`a`だけのテキストで数えました。

<!-- file: tests/answers/naive_answers_test.cpp -->
```cpp
TEST(NaiveAnswers, ComparingFromRightMovesWorstCase) {
    const std::string text(1000, 'a');
    EXPECT_EQ(naive::count_comparisons(text, "aaaaaaab"), 7944u);
    EXPECT_EQ(count_comparisons_from_right(text, "aaaaaaab"), 993u);
    EXPECT_EQ(naive::count_comparisons(text, "baaaaaaa"), 993u);
    EXPECT_EQ(count_comparisons_from_right(text, "baaaaaaa"), 7944u);
}
```

`aaaaaaab`は993回に減りました。しかし、`baaaaaaa`が7944回に増えました。最悪ケースは、なくなったのではなく、別の入力に移っただけです。

比べる順序だけでは足りません。比べて分かったことを、次にどこまでずらすかに生かす必要があります。末尾から比べる考え方は、第8章のHorspool法で役に立ちます。

### 4. 128 KiBの時間を予想する

長さが2倍になると4倍なので、64 KiBの約219ミリ秒から、870ミリ秒前後と予想できます。

この長さは**未計測**です。`->Range(4 << 10, 64 << 10)`の上限を`128 << 10`に変えて測ってください。予想から大きく外れたら、第3章の手順で、ばらつきや条件の違いを疑います。

## 第6章 KMP法

### 1. 失敗関数を手で求める

| `i` | `pattern[i]` | 前の`border` | 行うこと | `failure[i]` |
|---:|:-:|---:|---|---:|
| 0 | a | – | 1文字の文字列の境界は空だけ | 0 |
| 1 | b | 0 | `pattern[0]`=a × | 0 |
| 2 | a | 0 | `pattern[0]`=a ○ | 1 |
| 3 | c | 1 | `pattern[1]`=b × → 0に縮める、`pattern[0]`=a × | 0 |
| 4 | a | 0 | `pattern[0]`=a ○ | 1 |
| 5 | b | 1 | `pattern[1]`=b ○ | 2 |
| 6 | a | 2 | `pattern[2]`=a ○ | 3 |
| 7 | b | 3 | `pattern[3]`=c × → 1に縮める、`pattern[1]`=b ○ | 2 |

### 2. 最短の周期

長さ`b`の境界があれば、文字列を`size - b`だけずらすと自分自身と重なります。つまり、`size - b`は周期です。逆に、長さ以下の周期には、必ず対応する境界があります。最短の周期は、最長の境界に対応します。

`tests/answers/kmp_answers_test.cpp`

<!-- file: tests/answers/kmp_answers_test.cpp -->
```cpp
std::size_t shortest_period(std::string_view s) {
    return s.empty() ? 0 : s.size() - kmp::failure_function(s).back();
}
```

### 3. 無駄な比較を省く

<!-- file: tests/answers/kmp_answers_test.cpp -->
```cpp
std::vector<std::size_t> strong_failure_function(std::string_view pattern) {
    std::vector<std::size_t> strong = kmp::failure_function(pattern);
    for (std::size_t i = 0; i + 1 < pattern.size(); ++i) {
        const std::size_t border = strong[i];
        if (border > 0 && pattern[i + 1] == pattern[border]) {
            strong[i] = strong[border - 1];
        }
    }
    return strong;
}
```

`aabaaab`では`0, 1, 0, 0, 2, 1, 3`になります。前から順に計算するので、`strong[border - 1]`は、すでに無駄を省いた値です。

原論文は、この改良をすると、1文字を読む間に縮む回数がおよそlog_φ(m)以下（φは黄金比で約1.618）に収まることを示しています。基本形の失敗関数にこの保証はありません。`aaaa…`というパターンでは、1文字で`m-1`回縮むことがあります。

この関数は検索専用です。最長の境界の長さではなくなるので、練習問題2の周期の計算や、失敗関数自身を作る計算には使えません。

### 4. 分割されて届くデータを検索する

<!-- file: tests/answers/kmp_answers_test.cpp -->
```cpp
class StreamSearcher {
public:
    explicit StreamSearcher(std::string_view pattern)
        : searcher_(pattern), pattern_size_(pattern.size()) {}

    // 続きのデータを受け取り、新しく見つかった開始位置をpositionsに加える。
    void feed(std::string_view chunk, std::vector<std::size_t>& positions) {
        for (const char c : chunk) {
            matched_ = searcher_.advance(matched_, c);
            ++consumed_;
            if (matched_ == pattern_size_) {
                positions.push_back(consumed_ - pattern_size_);
            }
        }
    }

private:
    kmp::Searcher searcher_;
    std::size_t pattern_size_;
    std::size_t matched_ = 0;
    std::size_t consumed_ = 0;
};
```

分割の境目を越えて覚えておくのは、`matched_`と`consumed_`だけです。過去のデータを保存する必要はありません。`advance`の約束どおり、パターンは空でないものとします。

### 5. パターンを`ba…a`に変える

`naive`は、どの開始位置でも1文字目の`b`で失敗します。比較は開始位置ごとに1回なので、パターンの長さによらずO(n)になります。`kmp`も`matched`が0のまま進み、1文字につき1回の比較で終わります。

最悪の入力は、「長く一致してから失敗する」ことが必要です。同じ文字を同じ数だけ使っていても、`b`の位置だけで難しさが変わります。

時間は**未計測**です。計算量からは、両方とも線形で、パターンの長さによらないと予想できます。どちらが速いかは、計測して確かめてください。

## 第7章 Z algorithm

### 1. `abacabab`のZ配列

| `i` | 調べる前のZ-box | 覚えた分 | 比べた回数 | `z[i]` | 調べた後のZ-box |
|---:|---|---:|---:|---:|---|
| 1 | なし | 0 | 1 | 0 | なし |
| 2 | なし | 0 | 2 | 1 | `[2, 3)` |
| 3 | `[2, 3)`の外 | 0 | 1 | 0 | `[2, 3)` |
| 4 | `[2, 3)`の外 | 0 | 4 | 3 | `[4, 7)` |
| 5 | `[4, 7)`の中 | 0 | 1 | 0 | `[4, 7)` |
| 6 | `[4, 7)`の中 | 1 | 1 | 2 | `[6, 8)` |
| 7 | `[6, 8)`の中 | 0 | 1 | 0 | `[6, 8)` |

位置0は8なので、Z配列は`8 0 1 0 3 0 2 0`です。

### 2. 最短の周期

位置`i`から始まる部分が、文字列の終わりまで先頭と一致するなら、`i`だけずらしても重なります。つまり、`i`は周期です。条件は`i + z[i]`が全体の長さと等しいことで、最初に見つかった`i`が最短です。

`tests/answers/z_algorithm_answers_test.cpp`

<!-- file: tests/answers/z_algorithm_answers_test.cpp -->
```cpp
std::size_t shortest_period(std::string_view s) {
    const Values z = z::z_function(s);
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (i + z[i] == s.size()) {
            return i;
        }
    }
    return s.size();
}
```

見つからなければ、周期は全体の長さです。

### 3. 失敗関数を作る

位置`i`から`z[i]`文字一致するなら、`i`から`i + z[i] - 1`までの各位置で、`i`から始まり、そこで終わる境界があります。`i`が小さいほど境界は長いので、`i`を小さい順に調べ、**まだ決まっていない位置だけ**を埋めます。

<!-- file: tests/answers/z_algorithm_answers_test.cpp -->
```cpp
std::vector<std::size_t> failure_from_z(const std::vector<std::size_t>& z) {
    std::vector<std::size_t> failure(z.size());
    std::size_t covered = 1;
    for (std::size_t i = 1; i < z.size(); ++i) {
        for (; covered < i + z[i]; ++covered) {
            failure[covered] = covered - i + 1;
        }
    }
    return failure;
}
```

`covered`は、次に決める位置です。戻ることはないので、全体で線形時間です。乱数で作った3000個の文字列で、第6章の失敗関数と一致することを確かめました。

### 4. 区切り文字の落とし穴

<!-- file: tests/answers/z_algorithm_answers_test.cpp -->
```cpp
// 間違い：区切り文字がテキストに現れないと仮定している。
std::vector<std::size_t> find_all_with_separator(std::string_view text,
                                                 std::string_view pattern) {
    std::string joined(pattern);
    joined += '$';
    joined += text;
    const Values z = z::z_function(joined);
    Values positions;
    for (std::size_t start = 0; start + pattern.size() <= text.size(); ++start) {
        if (z[pattern.size() + 1 + start] == pattern.size()) {
            positions.push_back(start);
        }
    }
    return positions;
}
```

`"a$a"`から`"a"`を探すと、位置0を見落とし、位置2だけを答えます。つないだ文字列は`a$a$a`です。テキストの先頭に当たる位置2では、区切り文字の`$`とテキストの`$`が一致してしまい、`z`の値は1ではなく3になります。

`==`を`>=`に変えれば正しくなります。それなら、最初から区切り文字はいりません。

### 5. 遅くなるバグをテストで見つける

比較の回数を数え、`2n`回以下であることを確かめます。時間と違い、回数は何度動かしても同じなので、テストに向いています。文字を比べる部分を、外から渡せるようにしました。

<!-- file: tests/answers/z_algorithm_answers_test.cpp -->
```cpp
template <class Equal>
std::vector<std::size_t> z_function_with(std::string_view s, Equal equal) {
    std::vector<std::size_t> z(s.size());
    if (s.empty()) {
        return z;
    }
    z[0] = s.size();
    std::size_t left = 0;
    std::size_t right = 0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        std::size_t length = i < right ? std::min(right - i, z[i - left]) : 0;
        while (i + length < s.size() && equal(s[i + length], s[length])) {
            ++length;
        }
        z[i] = length;
        if (i + length > right) {
            left = i;
            right = i + length;
        }
    }
    return z;
}
```

テストでは、数えながら比べるラムダ式を渡します。

<!-- file: tests/answers/z_algorithm_answers_test.cpp -->
```cpp
TEST(ZAnswers, ComparisonsAreLinear) {
    std::mt19937 engine(20261229);
    for (const std::string_view alphabet : {"a", "ab"}) {
        const std::string s = random_text(engine, 10'000, alphabet);
        std::size_t comparisons = 0;
        const Values z = z_function_with(s, [&](char x, char y) {
            ++comparisons;
            return x == y;
        });
        EXPECT_EQ(z, z::z_function(s));
        EXPECT_LE(comparisons, 2 * s.size());
    }
}
```

`left`の更新を忘れたコードは、`a`だけの文字列で毎回最後まで比べ直すので、約`n²/2`回になり、このテストに失敗します。ただし、確かめているのは写しのほうです。実際の製品では、公開する関数そのものを、この形で作っておくとよいでしょう。

## 第8章 Horspool法からBoyer-Moore法へ

### 1. Horspool法で`banana`を探す

最後の`a`を除いた`banan`で、最も右の位置を調べます。`n`は位置4で幅1、`a`は位置3で幅2、`b`は位置0で幅5、そのほかは幅6です。

| 窓の位置 | 窓の中身 | 比べた回数 | 右端の文字 | ずらす幅 |
|---:|---|---:|---|---:|
| 0 | `a_bana` | 4 | `a` | 2 |
| 2 | `banana` | 6 | `a` | 2（**見つけた**） |
| 4 | `nana_a` | 2 | `a` | 2 |
| 6 | `na_and` | 1 | `d` | 6 |
| 12 | `_banan` | 1 | `n` | 1 |
| 13 | `banana` | 6 | `a` | 2（**見つけた**） |

比べた回数は、合計20回です。

### 2. `banana`の良い接尾辞の表

| 不一致の位置 | 良い接尾辞 | 使う候補 | ずらす幅 |
|---:|---|---|---:|
| 5 | （なし） | 1。左隣の`n` | 1 |
| 4 | `a` | 1。位置1の`a`（左隣は`b`） | 4 |
| 3 | `na` | 3。位置2の`na`は左隣が同じ`a` | 6 |
| 2 | `ana` | 1。位置1の`ana`（左隣は`b`） | 2 |
| 1 | `nana` | 3 | 6 |
| 0 | `anana` | 3 | 6 |

位置4では、右から2番目の`a`（位置3）を選びたくなります。しかし、その左隣は、不一致になったのと同じ`n`なので除きます。先頭が`b`なので、候補の2は一度も使えません。

### 3. 悪い文字の規則だけを使う

`tests/answers/boyer_moore_answers_test.cpp`

<!-- file: tests/answers/boyer_moore_answers_test.cpp -->
```cpp
// 悪い文字の規則だけを使ったときの、比較の回数を返す。
std::size_t count_with_bad_character_only(std::string_view text,
                                          std::string_view pattern) {
    std::size_t count = 0;
    std::size_t start = 0;
    while (start + pattern.size() <= text.size()) {
        std::size_t rest = pattern.size();
        while (rest > 0) {
            ++count;
            if (text[start + rest - 1] != pattern[rest - 1]) {
                break;
            }
            --rest;
        }
        std::size_t shift = 1;
        if (rest > 0) {
            const std::size_t last = pattern.rfind(text[start + rest - 1]) + 1;
            shift = rest > last ? rest - last : 1;
        }
        start += shift;
    }
    return count;
}
```

`a`だけのテキストから`baaa…`を探すと、`b`の位置で不一致になります。テキストの文字は`a`で、パターンの`a`はすべて、それより右にあります。規則が使えないので、毎回1つしかずらせません。長さ1000のテキストと10文字のパターンで、素朴な検索の最悪ケースと同じ9910回になりました。

### 4. 窓のすぐ右の文字を使う

次の窓は、必ず「すぐ右の文字」を含みます。その文字が、パターンの最も右に現れる位置に重なるようにずらします。最後の文字を除く必要はありません。現れなければ、その文字を飛び越えて、パターンの長さより1つ多くずらせます。

<!-- file: tests/answers/boyer_moore_answers_test.cpp -->
```cpp
// 窓のすぐ右の文字を見て、ずらす幅を決める。
std::vector<std::size_t> find_all_by_next_char(std::string_view text,
                                               std::string_view pattern) {
    std::array<std::size_t, 256> shift;
    shift.fill(pattern.size() + 1);
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        shift[to_index(pattern[i])] = pattern.size() - i;
    }
    std::vector<std::size_t> positions;
    std::size_t start = 0;
    while (start + pattern.size() <= text.size()) {
        if (text.substr(start, pattern.size()) == pattern) {
            positions.push_back(start);
        }
        if (start + pattern.size() == text.size()) {
            break;
        }
        start += shift[to_index(text[start + pattern.size()])];
    }
    return positions;
}
```

窓がテキストの終わりに達したら、すぐ右の文字はないので、そこで終わります。窓の中を比べる順番は自由なので、`==`でまとめて比べました。

### 5. 2種類の文字とHorspool法

<!-- bench: 08-skipping.json ms skip/{c}/{r} 4,16,64,256 horspool/random2@per_char,horspool/random2,boyer_moore/random2 -->
| パターン長 | Horspool：比較 | Horspool：時間 | BM：時間 |
|---|---|---|---|
| 4 | 1.37 | 5.29（3.0%） | 5.17（5.4%） |
| 16 | 0.357 | 1.36（1.2%） | 1.35（6.4%） |
| 64 | 1.19 | 3.96（2.8%） | 0.787（1.8%） |
| 256 | 0.824 | 3.12（1.4%） | 0.583（3.0%） |

Horspool法は、長くしても速くなるとは限りません。右端の文字は`a`か`b`のどちらかです。ずらす幅は、その2種類について、パターンの右端から最も近い位置を調べれば決まります。つまり、**右端の並び**だけで決まり、長さは関係ありません。計測に使ったパターンを調べると、次のようになっていました。

| パターン長 | 右端の8文字（長さ4は全体） | `a`の幅 | `b`の幅 |
|---:|---|---:|---:|
| 4 | `abab` | 1 | 2 |
| 16 | `bbbbbbba` | 13 | 1 |
| 64 | `bbababbb` | 3 | 1 |
| 256 | `aaabbbba` | 5 | 1 |

長さ16だけが目立って速いのは、右端に`b`が続き、`a`の幅がたまたま13と大きかったからです。Boyer-Moore法は一致した部分も使うので、長いほど速くなりました。

## 第9章 ローリングハッシュとRabin-Karp法

### 1. 法7のハッシュを更新する

最初の窓`314`は、314 ÷ 7 = 44 余り 6です。左端の重みは100で、7で割った余りは2です。

| 窓 | 左端の分 | 引く（負なら7を足す） | 10倍して右端を足す | ハッシュ |
|---|---|---:|---:|---:|
| `141` | 3 × 2 = 6 → 6 | 6 - 6 → 0 | 0 × 10 + 1 = 1 | 1 |
| `415` | 1 × 2 = 2 → 2 | 1 - 2 → 6 | 6 × 10 + 5 = 65 | 2 |
| `159` | 4 × 2 = 8 → 1 | 2 - 1 → 1 | 1 × 10 + 9 = 19 | 5 |
| `592` | 1 × 2 = 2 → 2 | 5 - 2 → 3 | 3 × 10 + 2 = 32 | 4 |
| `926` | 5 × 2 = 10 → 3 | 4 - 3 → 1 | 1 × 10 + 6 = 16 | 2 |

最後の窓を割り算で確かめると、926 ÷ 7 = 132 余り 2で、合っています。`415`も余りは2です。違う窓が、ここでも衝突しています。

### 2. 衝突する確率の上限

1つの窓では`(m - 1) ÷ 法`以下です。窓は約100万個（1,048,513個）あるので、どこかで衝突する確率は、これらを足した値以下です。

- 法が1,000,000,007：1,048,513 × 63 ÷ 1,000,000,007 ≒ 0.066。約7%
- 法が2の61乗程度：1,048,513 × 63 ÷ 2の61乗 ≒ 0.00000000003。約350億分の1

大きな法なら、偶然の衝突はまず起きません。ただし、掛け算の途中結果が64ビットに収まらないので、コードには工夫が必要です。また、これは基数を毎回ランダムに選び、相手に知られない場合の計算です。

### 3. 繰り返しがあるか

`tests/answers/rabin_karp_answers_test.cpp`

<!-- file: tests/answers/rabin_karp_answers_test.cpp -->
```cpp
// 長さsizeの部分文字列のうち、2回以上現れるものがあるか。sizeは1以上であること。
template <std::uint64_t Modulus = 1'000'000'007>
bool has_repeat(std::string_view text, std::size_t size) {
    if (size >= text.size()) {
        return false;
    }
    const RollingHash<Modulus> hasher(size);
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> seen;
    std::uint64_t value = hasher.hash(text.substr(0, size));
    for (std::size_t start = 0;; ++start) {
        std::vector<std::size_t>& candidates = seen[value];
        for (const std::size_t earlier : candidates) {
            if (text.substr(earlier, size) == text.substr(start, size)) {
                return true;
            }
        }
        candidates.push_back(start);
        if (start + size == text.size()) {
            return false;
        }
        value = hasher.roll(value, text[start], text[start + size]);
    }
}
```

これまでに見た窓の位置を、ハッシュごとに覚えます。同じハッシュの窓があれば、文字を比べて確かめます。テストでは法を7にして、衝突が多くても正しく答えることを確かめました。

### 4. 時間が同じになるパターンの数

`find`は、512個で約51ミリ秒なので、1個あたり約0.1ミリ秒です。ハッシュは、64個で約14ミリ秒、512個で約16ミリ秒です。15ミリ秒ほどを0.1ミリ秒で割り、約150個と見積もれます。

これは見積もりで、**未計測**です。`many`の`Range`を変え、128個や256個で確かめてください。パターンの長さや、テキストの種類を変えると、境目も動きます。

## 第10章 Shift-Or法

### 1. `ababa`から`aba`を探す

マスクは、`a`が`010`、`b`が`101`です。最初の状態は`111`です。

| 位置 | 読んだ文字 | ずらした状態 | マスク | 新しい状態 | |
|---:|---|---|---|---|---|
| 0 | `a` | `110` | `010` | `110` |  |
| 1 | `b` | `100` | `101` | `101` |  |
| 2 | `a` | `010` | `010` | `010` | **見つけた** |
| 3 | `b` | `100` | `101` | `101` |  |
| 4 | `a` | `010` | `010` | `010` | **見つけた** |

位置2と4を読んだときに、左端が0になります。開始位置は0と2です。重なる一致も、特別な処理をせずに見つかります。

### 2. 大文字と小文字を区別しない

`tests/answers/shift_or_answers_test.cpp`

<!-- file: tests/answers/shift_or_answers_test.cpp -->
```cpp
// 英字の大文字と小文字を区別しないパターンを作る。
std::vector<shift_or::CharSet> ignoring_case(std::string_view pattern) {
    std::vector<shift_or::CharSet> sets;
    for (const char c : pattern) {
        shift_or::CharSet set;
        set.set(to_index(c));
        if (('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z')) {
            set.set(to_index(static_cast<char>(c ^ 0x20)));
        }
        sets.push_back(set);
    }
    return sets;
}
```

ASCIIでは、英字の大文字と小文字は、0x20のビットだけが違います。`^ 0x20`で、そのビットを反転させます。英字かどうかを先に確かめないと、`@`と`` ` ``のような、無関係な記号まで同じ扱いになります。

### 3. 長いパターン

<!-- file: tests/answers/shift_or_answers_test.cpp -->
```cpp
// 複数の64ビット整数を並べて、長いパターンの状態を表す。
std::vector<std::size_t> find_all_multiword(std::string_view text,
                                            std::string_view pattern) {
    std::vector<std::size_t> positions;
    if (pattern.empty()) {
        for (std::size_t i = 0; i <= text.size(); ++i) {
            positions.push_back(i);
        }
        return positions;
    }
    const std::size_t words = (pattern.size() + 63) / 64;
    std::vector<std::uint64_t> mask(256 * words, ~std::uint64_t{0});
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        mask[to_index(pattern[i]) * words + i / 64] &= ~(std::uint64_t{1} << (i % 64));
    }
    const std::uint64_t accept = std::uint64_t{1} << ((pattern.size() - 1) % 64);
    std::vector<std::uint64_t> state(words, ~std::uint64_t{0});
    for (std::size_t i = 0; i < text.size(); ++i) {
        std::uint64_t carry = 0;
        for (std::size_t w = 0; w < words; ++w) {
            const std::uint64_t next_carry = state[w] >> 63;
            state[w] = (state[w] << 1) | carry | mask[to_index(text[i]) * words + w];
            carry = next_carry;
        }
        if ((state[words - 1] & accept) == 0) {
            positions.push_back(i + 1 - pattern.size());
        }
    }
    return positions;
}
```

左へずらすと、各整数の左端のビットがあふれます。それを`carry`に取っておき、次の整数の右端に入れます。先頭の整数の右端には0を入れます。`carry`の最初の値が0なのは、「新しい候補がある」という意味です。

パターンの長さを`m`とすると、1文字あたり`m ÷ 64`（切り上げ）回の演算で済みます。最悪の場合も、これより増えません。

### 4. どちらに有利か

256文字なら、整数は4つ必要です。どの入力でも、1文字ごとに4つすべてを更新します。

- 英文：10.3節のコードは、先頭の64文字だけを見て、残りをほとんど比べません。整数1つで済むので、練習問題3の検索のほうが遅くなると予想できます
- `a`だけのテキスト：10.3節のコードは、毎回192文字を比べています。練習問題3の検索は、更新が4回に増えるだけなので、有利になる可能性があります

これは予想で、**未計測**です。

## 第11章 SIMDによる検索

### 1. `tin ten ton tan`から`tan`を探す

| 開始位置 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 先頭の文字 | `t` | `i` | `n` | 空白 | `t` | `e` | `n` | 空白 |
| `t`と同じか | **1** | 0 | 0 | 0 | **1** | 0 | 0 | 0 |
| 末尾の文字 | `n` | 空白 | `t` | `e` | `n` | 空白 | `t` | `o` |
| `n`と同じか | **1** | 0 | 0 | 0 | **1** | 0 | 0 | 0 |
| 両方とも同じか | **1** | 0 | 0 | 0 | **1** | 0 | 0 | 0 |

残る候補は0と4です。どちらも`tin`、`ten`なので、全体を比べると一致しません。

一致する場所は、開始位置12です。次の8個は、開始位置8から始まります。しかし、末尾の文字を8個読むには、位置17まで必要です。テキストは15文字なので、残りは1つずつ調べます。

### 2. 文字を数える

`tests/answers/simd_search_answers_test.cpp`

<!-- file: tests/answers/simd_search_answers_test.cpp -->
```cpp
// SSE2を使い、文字cの個数を16バイトずつ数える。
std::size_t count_char_sse2(std::string_view text, char c) {
    const __m128i target = _mm_set1_epi8(c);
    std::size_t count = 0;
    std::size_t i = 0;
    for (; i + 16 <= text.size(); i += 16) {
        const __m128i block =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(text.data() + i));
        const auto mask = static_cast<std::uint32_t>(
            _mm_movemask_epi8(_mm_cmpeq_epi8(block, target)));
        count += static_cast<std::size_t>(std::popcount(mask));
    }
    return count + static_cast<std::size_t>(std::ranges::count(text.substr(i), c));
}
```

`std::popcount`は、1のビットを数える、C++20の関数です。このファイルは`/arch:AVX2`を付けずにコンパイルするので、標準ライブラリの関数を自由に使えます。

### 3. SSE2で検索する

<!-- file: tests/answers/simd_search_answers_test.cpp -->
```cpp
// SSE2を使い、先頭と末尾の文字で候補を絞る。
std::vector<std::size_t> find_all_sse2(std::string_view text,
                                       std::string_view pattern) {
    std::vector<std::size_t> positions;
    if (pattern.empty()) {
        for (std::size_t i = 0; i <= text.size(); ++i) {
            positions.push_back(i);
        }
        return positions;
    }
    const std::size_t last = pattern.size() - 1;
    const __m128i first_char = _mm_set1_epi8(pattern.front());
    const __m128i last_char = _mm_set1_epi8(pattern.back());
    std::size_t start = 0;
    for (; start + last + 16 <= text.size(); start += 16) {
        const char* const p = text.data() + start;
        const __m128i heads = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
        const __m128i tails =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + last));
        const __m128i both = _mm_and_si128(_mm_cmpeq_epi8(heads, first_char),
                                           _mm_cmpeq_epi8(tails, last_char));
        auto candidates = static_cast<std::uint32_t>(_mm_movemask_epi8(both));
        for (; candidates != 0; candidates &= candidates - 1) {
            const std::size_t at =
                start + static_cast<std::size_t>(std::countr_zero(candidates));
            if (text.substr(at, pattern.size()) == pattern) {
                positions.push_back(at);
            }
        }
    }
    for (; start + pattern.size() <= text.size(); ++start) {
        if (text.substr(start, pattern.size()) == pattern) {
            positions.push_back(start);
        }
    }
    return positions;
}
```

変わるのは、幅と、組み込み関数の名前だけです。`std::countr_zero`もC++20の関数で、右端から続く0の個数、つまり最も右の1の位置を返します。

### 4. 絞り込む位置を選ぶ

計測に使ったテキストで、パターンの各バイトがどのくらい現れるかを数えました。テキスト全体に対する割合です。

- 0xE3（位置0、3、6、9、15）：約23%
- 0x81（位置2、4、7、10）：約17%
- 0xAA（位置8、「な」の3バイト目）：約0.5%
- 0xB1（位置14、「話」の3バイト目）：約0.3%

珍しい位置8と14を選ぶと、残る候補は大きく減ると予想できます。

パターンを受け取ったときに、計測用のテキストの一部でバイトの出現回数を数え、最も少ない2つの位置を選ぶ方法もあります。位置が変わっても、一致する場所を捨てないことは変わりません。ただし、読む範囲がテキストを越えないよう、ループの条件を見直す必要があります。

速さは**未計測**です。

## 第12章 標準ライブラリの検索と比べ、使い分けを決める

### 1. どの検索を選ぶか

1. **Shift-Or法。** パターンを他人が決められ、遅くなると困るので、12.4節の3番に当たります。20文字なら64ビットに収まります。ただし、漢字やひらがなは、UTF-8で1文字3バイトです。20文字の日本語は60バイトですが、4バイトの文字が続くと64バイトを超えます。バイト数を調べ、超えたらKMP法に切り替えます（練習問題3）
2. **標準の`find`。** テキストが短く、毎回パターンが変わるので、準備の費用を取り戻せません。質問4の表では、32バイトでも256バイトでも、標準の`find`が最も短い時間でした

### 2. 重ならない一致

`tests/answers/choosing_search_answers_test.cpp`

<!-- file: tests/answers/choosing_search_answers_test.cpp -->
```cpp
// 重なる一致を除き、左から順に探す。patternは空でないこと。
std::vector<std::size_t> find_all_non_overlapping(std::string_view text,
                                                  std::string_view pattern) {
    std::vector<std::size_t> positions;
    for (std::size_t at = text.find(pattern); at != std::string_view::npos;
         at = text.find(pattern, at + pattern.size())) {
        positions.push_back(at);
    }
    return positions;
}
```

見つけた後、1文字ではなく、パターンの長さだけ進みます。空のパターンを渡すと、同じ場所から進まず、終わらなくなります。このため、空でないことを呼び出す側の条件にしました。

### 3. 最悪の場合を保証する

<!-- file: tests/answers/choosing_search_answers_test.cpp -->
```cpp
// 最悪の場合でも、テキストの長さに比例する時間で終わる検索を選ぶ。
std::vector<std::size_t> find_all_guarded(std::string_view text,
                                          std::string_view pattern) {
    if (pattern.size() <= shift_or::word_size) {
        return shift_or::find_all(text, pattern);
    }
    return kmp::find_all(text, pattern);
}
```

どちらを選んでも、テキストの長さに比例する時間で終わります。64、65文字の境目も、テストで確かめました。

### 4. 自分のファイルで比べる

結果は、ファイルと語によって変わります。次の点を確かめてください。

- どの方法でも、見つかった個数が同じか。違えば、速さを比べる前に間違いを直す
- 9回ほど繰り返し、ばらつきを調べたか
- 差が2倍未満のものを、「速い」と判断していないか

## 第13章 回文を探す

### 1. `aaba`を調べる

| 中心 | 場所 | 鏡の位置 | 残り | 使い回す長さ | 比べた回数 | 長さ | 調べた後の右端 |
|---:|---|---:|---:|---:|---:|---:|---:|
| 0 | 間 | — | — | 0 | 0 | 0 | 0 |
| 1 | `a` | — | — | 0 | 0 | 1 | 2 |
| 2 | 間 | — | — | 0 | 1 | 2 | 4 |
| 3 | `a` | 1 | 1 | 1 | 1 | 1 | 4 |
| 4 | 間 | — | — | 0 | 1 | 0 | 4 |
| 5 | `b` | — | — | 0 | 1 | 3 | 8 |
| 6 | 間 | 4 | 2 | 0 | 1 | 0 | 8 |
| 7 | `a` | 3 | 1 | 1 | 0 | 1 | 8 |
| 8 | 間 | — | — | 0 | 0 | 0 | 8 |

比べた回数は、全部で5回です。最も長いのは、中心5の`aba`です。

中心3では、鏡の位置1から長さ1を使い回します。残りも1なので、その先は分かりません。広げてみると、番号1の`a`と番号5の`b`が違うので、長さは1のままです。

### 2. 回文の個数

`tests/answers/manacher_answers_test.cpp`

<!-- file: tests/answers/manacher_answers_test.cpp -->
```cpp
// 空でない回文の個数を返す。位置が違えば、別のものとして数える。
std::size_t count_palindromes(std::string_view text) {
    std::size_t count = 0;
    for (const std::size_t length : manacher::palindrome_lengths(text)) {
        count += (length + 1) / 2;
    }
    return count;
}
```

中心が同じ回文は、最も長いものから、両端を1文字ずつ削って作れます。長さが5なら、5、3、1の3個です。長さが4なら、4、2の2個です。どちらも`(長さ + 1) / 2`で求められます。

すべての部分文字列を調べる方法と、300個のランダムな文字列で比べ、同じ結果になることを確かめました。

### 3. 後ろに足して回文にする

<!-- file: tests/answers/manacher_answers_test.cpp -->
```cpp
// 後ろに文字を足して回文にするとき、足りない文字の最小の個数を返す。
std::size_t characters_to_append(std::string_view text) {
    const std::vector<std::size_t> lengths = manacher::palindrome_lengths(text);
    for (std::size_t center = text.size(); center < lengths.size(); ++center) {
        // 回文の右端が、テキストの末尾に届いているか。
        if (center + lengths[center] == text.size() * 2) {
            return text.size() - lengths[center];
        }
    }
    return 0;
}
```

テキストの末尾に届いている回文のうち、最も長いものを探します。その回文より前にある文字を、逆順にして後ろに足せば、全体が回文になります。

右端の番号は、`中心 + 長さ`です。これが`2n`なら、末尾に届いています。左の中心から順に調べるので、最初に見つかったものが最も長くなります。前半の中心では末尾に届かないので、`n`番から始めます。

### 4. メモリーを減らす

1 MiBのテキストでは、中心は約210万個です。`std::size_t`は8バイトなので約16 MiB、`std::uint32_t`なら約8 MiBになります。

書き込むメモリーが半分になるので、時間が減る可能性があります。一方、計算の途中で型を変える手間が増えるかもしれません。結果は**未計測**です。また、`2n`が`std::uint32_t`で表せる範囲、つまり約21億文字までしか扱えなくなります。

## 第14章 トライ

### 1. ノードの数

```
（根）
├─ t
│  ├─ o ●to
│  └─ e
│     ├─ a ●tea
│     ├─ d ●ted
│     └─ n ●ten
└─ i
   └─ n ●in
      └─ n ●inn
```

根を含めて10個です。`tests/answers/trie_answers_test.cpp`の`NodeCount`でも確かめています。

### 2. 辞書の語に区切る

<!-- file: tests/answers/trie_answers_test.cpp -->
```cpp
// テキストの先頭から、辞書で最も長い語を切り出すことを繰り返す。
// 当てはまる語がなければ、1バイトを1つの語とする。
std::vector<std::string_view> split_longest(std::string_view text,
                                            const trie::SortedTrie& dictionary) {
    std::vector<std::string_view> words;
    while (!text.empty()) {
        const auto match = dictionary.longest_prefix(text);
        const std::size_t length = match && match->length > 0 ? match->length : 1;
        words.push_back(text.substr(0, length));
        text.remove_prefix(length);
    }
    return words;
}
```

`東京都に住む`を、`東京都`、`に`、`住む`に区切れます。辞書に`東京`と`都`があっても、長い`東京都`が選ばれます。

いつも最も長い語を取る方法が、正しい区切りになるとは限りません。また、辞書にない日本語の文字は、1バイトずつに分かれてしまいます。文字の単位で進める方法は、第32章で扱います。

### 3. 最初の子と次の兄弟

<!-- file: tests/answers/trie_answers_test.cpp -->
```cpp
// 最初の子と、次の兄弟だけを持つトライ。語があるかどうかだけを調べる。
class SiblingTrie {
public:
    void insert(std::string_view key) {
        std::uint32_t node = 0;
        for (const char c : key) {
            std::uint32_t child = find_child(node, c);
            if (child == 0) {
                child = static_cast<std::uint32_t>(nodes_.size());
                nodes_.push_back(
                    {.next_sibling = nodes_[node].first_child, .label = c});
                nodes_[node].first_child = child;
            }
            node = child;
        }
        nodes_[node].is_word = true;
    }

    bool contains(std::string_view key) const {
        std::uint32_t node = 0;
        for (const char c : key) {
            node = find_child(node, c);
            if (node == 0) {
                return false;
            }
        }
        return nodes_[node].is_word;
    }

    static constexpr std::size_t node_bytes() {
        return sizeof(Node);
    }

private:
    struct Node {
        std::uint32_t first_child = 0;
        std::uint32_t next_sibling = 0;
        char label = '\0';
        bool is_word = false;
    };

    std::uint32_t find_child(std::uint32_t node, char c) const {
        std::uint32_t child = nodes_[node].first_child;
        while (child != 0 && nodes_[child].label != c) {
            child = nodes_[child].next_sibling;
        }
        return child;
    }

    std::vector<Node> nodes_ = std::vector<Node>(1);
};
```

番号が2つで8バイト、文字と印で2バイトです。4バイトの境界にそろえるための余りが2バイト付いて、12バイトになります。`.next_sibling = ...`は、メンバーの名前を書いて初期化する、C++20の書き方です。

新しい子は、兄弟の先頭に入れました。文字の順には並ばないので、辞書の順に訪ねたいときは、入れる場所を探す必要があります。

### 4. 大きさを計算する

10,000語の音節の語では、1語あたり約3.31個のノードがあります。12バイトを掛けると、約40バイトです。整列トライの約132バイトの3分の1以下になります。

一方、子を探すには、兄弟を順にたどります。根の近くのように子の多いノードでは、時間がかかりそうです。小さいのでキャッシュに入りやすい、という有利な点もあります。検索の時間は**未計測**です。

## 第15章 Aho-Corasick法

### 1. `ab`、`bab`、`ba`

| 番号 | 接頭辞 | 失敗リンクの先 | ここで終わるパターン |
|---:|---|---|---|
| 0 | （根） | — |  |
| 1 | `a` | 0（根） |  |
| 2 | `ab` | 3（`b`） | `ab` |
| 3 | `b` | 0（根） |  |
| 4 | `ba` | 1（`a`） | `ba` |
| 5 | `bab` | 2（`ab`） | `bab`、`ab` |

`abbab`を調べると、次のようになります。

| 位置 | 文字 | たどる道 | 着いたノード | 見つけたパターン |
|---:|---|---|---|---|
| 0 | `a` | 0 → 1 | 1（`a`） |  |
| 1 | `b` | 1 → 2 | 2（`ab`） | `ab`（位置0） |
| 2 | `b` | 2 → 3 → 0 → 3 | 3（`b`） |  |
| 3 | `a` | 3 → 4 | 4（`ba`） | `ba`（位置2） |
| 4 | `b` | 4 → 5 | 5（`bab`） | `bab`（位置2）、`ab`（位置3） |

位置2の`b`では、ノード2に子がないので、失敗リンクでノード3へ移ります。ノード3にも`b`の子はないので、根へ移り、そこから`b`でノード3へ進みます。

### 2. 少しずつ届くテキスト

`tests/answers/aho_corasick_answers_test.cpp`

<!-- file: tests/answers/aho_corasick_answers_test.cpp -->
```cpp
// 少しずつ届くテキストから、一致の数を数える。
class StreamCounter {
public:
    explicit StreamCounter(const std::vector<std::string>& patterns)
        : searcher_(patterns) {}

    void read(std::string_view part) {
        for (const char c : part) {
            node_ = searcher_.advance(node_, c);
            searcher_.for_each_pattern(node_,
                                       [&](std::size_t, std::size_t) { ++count_; });
        }
    }

    std::size_t count() const {
        return count_;
    }

private:
    aho_corasick::SortedSearcher searcher_;
    trie::NodeId node_ = 0;
    std::size_t count_ = 0;
};
```

覚えておくのは、今のノードの番号だけです。`us`、`h`、`ers us`のように分かれて届いても、`she`や`hers`を見落としません。届いたテキストを保存する必要もありません。

### 3. 隠す

<!-- file: tests/answers/aho_corasick_answers_test.cpp -->
```cpp
// パターンが現れる部分を、すべて*に置き換える。
std::string mask(std::string_view text, const std::vector<std::string>& patterns) {
    const aho_corasick::SortedSearcher searcher(patterns);
    std::string result(text);
    trie::NodeId node = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        node = searcher.advance(node, text[i]);
        std::size_t longest = 0;
        searcher.for_each_pattern(node, [&](std::size_t length, std::size_t) {
            longest = std::max(longest, length);
        });
        std::fill_n(result.begin() + static_cast<std::ptrdiff_t>(i + 1 - longest),
                    longest, '*');
    }
    return result;
}
```

同じ位置で終わるパターンのうち、最も長いものを隠せば、短いものも一緒に隠れます。`for_each_pattern`は長い順に渡すので、最初の1つだけを使うこともできます。

長いパターンが何度も重なると、同じ場所を何度も`*`にします。最悪の場合は、テキストの長さと、最も長いパターンの長さの積に比例します。

### 4. 文字を小さな番号に変える

パターンに現れる文字に、1から順に番号を付けます。現れない文字は、すべて0にします。どのパターンにも含まれない文字なので、まとめて「根に戻る」と扱えます。

長さが同じパターンの計測では、文字は26種類です。欄は27個で済むので、1ノードは1,024バイトから108バイトになり、表全体は約59 MBから約6 MBになります。

検索では、文字を番号に変えるために、表を引く回数が1文字あたり1回増えます。パターンが少ないときは遅くなり、多いときは、キャッシュに収まりやすくなって速くなると予想できます。時間は**未計測**です。

## 第16章 トライを小さくする

### 1. 基数木を作る

```
test                 team を加える         tea を加える          toast を加える
（根）               （根）               （根）               （根）
└─ test ●            └─ te                └─ te                └─ t
                        ├─ am ●              ├─ a ●tea             ├─ e
                        └─ st ●              │  └─ m ●team         │  ├─ a ●tea
                                             └─ st ●test           │  │  └─ m ●team
                                                                   │  └─ st ●test
                                                                   └─ oast ●toast
```

ノードの数は、2、4、5、7です。`toast`を加えると、`te`が`t`と`e`に切り分けられます。

### 2. 基数木の`longest_prefix`

`include/stralgo/radix_tree.hpp`

<!-- file: include/stralgo/radix_tree.hpp -->
```cpp
    // textの先頭にある語のうち、最も長いものを返す。
    std::optional<PrefixMatch> longest_prefix(std::string_view text) const {
        std::optional<PrefixMatch> best;
        NodeId node = 0;
        std::size_t length = 0;
        while (true) {
            if (nodes_[node].value) {
                best = PrefixMatch{length, *nodes_[node].value};
            }
            const std::string_view rest = text.substr(length);
            if (rest.empty()) {
                return best;
            }
            node = nodes_[node].children.find(rest.front());
            if (node == 0 || !rest.starts_with(label(node))) {
                return best;
            }
            length += label(node).size();
        }
    }
```

ノードに着くたびに、値があれば覚え直します。トライの`longest_prefix`と違うのは、1文字ではなく、ラベルの長さだけ進むことです。ラベルの途中で合わなくなったら、それまでに覚えたものを返します。

### 3. 保存して読み込む

`tests/answers/compact_trie_answers_test.cpp`

<!-- file: tests/answers/compact_trie_answers_test.cpp -->
```cpp
std::vector<std::byte> to_bytes(const DoubleArray& dictionary) {
    const std::span<const std::byte> bytes = std::as_bytes(dictionary.units());
    return {bytes.begin(), bytes.end()};
}
```

<!-- file: tests/answers/compact_trie_answers_test.cpp -->
```cpp
// bytesは、同じ種類のコンピューターでto_bytesが作ったものであること。
std::optional<DoubleArray> from_bytes(std::span<const std::byte> bytes) {
    if (bytes.empty() || bytes.size() % sizeof(DoubleArray::Unit) != 0) {
        return std::nullopt;
    }
    std::vector<DoubleArray::Unit> units(bytes.size() / sizeof(DoubleArray::Unit));
    std::memcpy(units.data(), bytes.data(), bytes.size());
    return DoubleArray(std::span<const DoubleArray::Unit>(units));
}
```

`std::as_bytes`は、配列の中身をバイト列として見る、C++20の関数です。整数の並び方はコンピューターの種類によって違うことがあるので、同じ種類のコンピューターで使うことを条件にしました。

この関数は、長さしか確かめていません。壊れたデータや、他人が作ったデータを読むと、`base`が配列の外を指すかもしれません。**信頼できないファイルを読むなら、すべての`base`が範囲に収まることも確かめてください。**

### 4. 子の文字をたどれるようにする

1つの欄は8バイトです。1バイトの情報を2つ足し、別の配列に入れれば、1つの欄につき2バイト、全体で25%増えます。同じ構造体に入れると、4バイトの境界にそろえるため、12バイトになります。

最初の子から順に兄弟をたどれるので、試す回数は256回から、実際の子の数に減ります。集める時間は、大きく短くなると予想できます。語を1つ探す処理は変わりませんが、同じ構造体に入れると、キャッシュに収まる欄が減ります。時間は**未計測**です。

## 第17章 文字列のソート

### 1. 5語を分ける

| 見る文字 | 分ける語 | 結果 |
|---|---|---|
| 1文字目 | to tea ten te i | i: i、t: to tea ten te |
| 2文字目 | to tea ten te | e: tea ten te、o: to |
| 3文字目 | tea ten te | 終わり: te、a: tea、n: ten |

順につなげると、`i`、`te`、`tea`、`ten`、`to`です。

### 2. 末尾の文字から並べる

`tests/answers/string_sort_answers_test.cpp`

<!-- file: tests/answers/string_sort_answers_test.cpp -->
```cpp
// 長さがすべてlengthの語を、末尾の文字から順に分配して並べる。
void lsd_radix_sort(std::vector<std::string_view>& words, std::size_t length) {
    std::vector<std::string_view> buffer(words.size());
    for (std::size_t depth = length; depth-- > 0;) {
        std::array<std::size_t, 257> next{};
        for (const std::string_view word : words) {
            ++next[to_index(word[depth]) + 1];
        }
        for (std::size_t c = 0; c < 256; ++c) {
            next[c + 1] += next[c];
        }
        for (const std::string_view word : words) {
            buffer[next[to_index(word[depth])]++] = word;
        }
        words.swap(buffer);
    }
}
```

末尾の文字で並べた後、その1つ前の文字で並べます。1つ前の文字が同じ語どうしは、**前の回に決めた順序のまま**でなければなりません。順序を変えると、末尾の文字で並べた結果が失われます。同じ値の順序を保つソートを、**安定なソート**と呼びます。

この方法は、LSD基数ソート（least significant digit radix sort）と呼ばれます。すべての文字を必ず読むので、先頭の数文字で区別できる長い語には向きません。

### 3. 切り替える大きさを変える

`detail::small`を変えて、`release`で計測し直します。2では、わずかな語のために257個の欄を調べる回数が増え、MSD基数ソートが遅くなると予想できます。64では、挿入ソートが同じ文字を読み直す回数が増えます。時間は**未計測**です。

### 4. 共通の接頭辞を先に求める

最初の語と、ほかの語を順に比べれば、全体の共通の接頭辞の長さが分かります。1語ずつ続けて読むので、10万語を100回訪れることはなくなります。

この章の「先頭100文字が共通の語」では、短くなると予想できます。ただし、組ごとに接頭辞が違うパスの形の語では、最初の1回だけでは足りません。組ごとに求める必要があります。時間は**未計測**です。

## 第18章 接尾辞配列

### 1. `abab`の接尾辞配列

| 位置 | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| 文字 | `a` | `b` | `a` | `b` |
| 1文字の順位 | 0 | 1 | 0 | 1 |
| 組（1文字、次の1文字） | (0, 2) | (1, 1) | (0, 2) | (1, 0) |
| 2文字の順位 | 0 | 2 | 0 | 1 |
| 組（2文字、次の2文字） | (0, 1) | (2, 2) | (0, 0) | (1, 0) |
| 4文字の順位 | 1 | 3 | 0 | 2 |

順位の小さい順に位置を並べて、`[2, 0, 3, 1]`です。

### 2. 最も小さい回転

`tests/answers/suffix_array_answers_test.cpp`

<!-- file: tests/answers/suffix_array_answers_test.cpp -->
```cpp
// 文字列を回転させたもののうち、辞書順で最も小さいものを返す。
std::string smallest_rotation(const std::string& text) {
    const std::string twice = text + text;
    for (const std::uint32_t i : suffix_array::build_doubling(twice)) {
        if (i < text.size()) {
            return twice.substr(i, text.size());
        }
    }
    return text;
}
```

文字列を2つつなげると、すべての回転が、その中に部分文字列として現れます。前半から始まる接尾辞のうち、最も順位の小さいものを選びます。

2つの回転が同じ文字列の場合は、どちらを選んでも結果は変わりません。

### 3. 計数ソートに置き換える

順位は`0`から`n-1`までの整数なので、組の後半、前半の順に計数ソートを行えば、1回の並べ替えが`O(n)`になります。第17章の練習問題2の方法です。繰り返しは約`log n`回なので、全体は`O(n log n)`です。

第20章と第21章では、さらに`log n`もなくします。

### 4. 元が取れる回数

```
元が取れる回数 = 索引を作る時間 ÷（findの1回の時間 − 索引の1回の時間）
```

索引の1回の時間は、`find`に比べて十分に小さいので、ほとんど無視できます。値は、テキストの大きさと内容によって変わります。必ず自分のデータで測ってください。

## 第19章 LCP配列とKasaiのアルゴリズム

### 1. `abab`のLCP配列

接尾辞配列は`[2, 0, 3, 1]`です。

| 位置 | 接尾辞 | 順位 | 1つ上 | 比べずに分かる長さ | LCP |
|---|---|---|---|---|---|
| 0 | `abab` | 1 | `ab` | 0 | 2 |
| 1 | `bab` | 3 | `b` | 1 | 1 |
| 2 | `ab` | 0 | なし | — | — |
| 3 | `b` | 2 | `abab` | 0 | 0 |

順位の順に並べ直すと、LCP配列は`[0, 2, 0, 1]`です。

### 2. 異なる部分文字列の数

`tests/answers/suffix_array_answers_test.cpp`

<!-- file: tests/answers/suffix_array_answers_test.cpp -->
```cpp
// 空文字列を除いた、異なる部分文字列の数を返す。
std::size_t count_distinct_substrings(std::string_view text) {
    const auto sa = suffix_array::build_doubling(text);
    const auto lcp = lcp_array::build(text, sa);
    std::size_t count = 0;
    for (std::size_t i = 0; i < sa.size(); ++i) {
        count += text.size() - sa[i] - lcp[i];
    }
    return count;
}
```

長さ`k`の接尾辞には、空でない接頭辞が`k`個あります。そのうち、1つ上の接尾辞と共通するLCP個は、すでに数えています。残りを足せば、重複なく数えられます。

`banana`では、接尾辞の長さの合計21から、LCPの合計6を引いて、15です。

### 3. 3回以上現れる部分文字列

3回現れる部分文字列は、**連続する3つの接尾辞**の共通の接頭辞です。その長さは、隣り合う2つのLCPの小さいほうです。`min(lcp[i], lcp[i+1])`が最大になる場所を探します。

一般に`k`回以上なら、連続する`k-1`個のLCPの最小値の、最大を求めます。

### 4. 自分の文章で測る

この章の英文は、16種類の文を並べ替えて作りました。同じ文が何度も現れるので、LCPの平均は約158文字です。実際の文章では、決まった言い回しを除いて、長い一致は少ないはずです。値は**未計測**です。

## 第20章 誘導ソート

### 1. `banana`の誘導ソート

| 位置 | 0 | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|---|
| 文字 | `b` | `a` | `n` | `a` | `n` | `a` |
| 型 | L | S | L | S | L | L |
| LMS |  | ● |  | ● |  |  |

LMSを正しく並べると、`[3, 1]`です。

| 順位 | 0 | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|---|
| バケット | `a` | `a` | `a` | `b` | `n` | `n` |
| 手順1の後 | · | 3 | 1 | · | · | · |
| 手順2の後 | 5 | 3 | 1 | 0 | 4 | 2 |
| 手順3の後 | 5 | 3 | 1 | 0 | 4 | 2 |

### 2. LMSがない場合

`aaaa`は、すべてL型です。最後の接尾辞3だけを、最初に置きます。左から読むと、3から2、2から1、1から0が順に置かれ、`[3, 2, 1, 0]`になります。短い接尾辞ほど小さいので、正しい順序です。

### 3. 接尾辞配列を確かめる

`tests/answers/sa_is_answers_test.cpp`

<!-- file: tests/answers/sa_is_answers_test.cpp -->
```cpp
// saがtextの接尾辞配列かどうかを、文字数に比例する時間で確かめる。
bool is_suffix_array(std::string_view text, const Positions& sa) {
    const std::size_t n = text.size();
    if (sa.size() != n) {
        return false;
    }
    std::vector<std::size_t> rank(n + 1, n + 1);
    rank[n] = 0;  // 空の接尾辞は、どれよりも小さい。
    for (std::size_t k = 0; k < n; ++k) {
        if (sa[k] >= n || rank[sa[k]] != n + 1) {
            return false;  // 範囲の外か、同じ位置が2回現れた。
        }
        rank[sa[k]] = k + 1;
    }
    for (std::size_t k = 1; k < n; ++k) {
        const std::size_t a = sa[k - 1];
        const std::size_t b = sa[k];
        const std::size_t x = to_index(text[a]);
        const std::size_t y = to_index(text[b]);
        if (x > y || (x == y && rank[a + 1] > rank[b + 1])) {
            return false;
        }
    }
    return true;
}
```

確かめることは2つです。1つは、`0`から`n-1`までの位置が、1回ずつ現れること。もう1つは、隣り合う2つが正しい順序であることです。先頭の文字が同じなら、1つ後ろの順位を見るだけで済みます。

この関数は、100万文字のように、素朴な正解役では時間がかかる入力のテストに使えます。

## 第21章 SA-IS

### 1. `banana`

| 順番 | LMSの位置 | LMS部分文字列 | 名前 |
|---|---|---|---|
| 0 | 3 | `ana`（末尾） | 0 |
| 1 | 1 | `ana` | 1 |

短い列は`[1, 0]`です。名前がすべて違うので、再帰は要りません。LMSの順序は`[3, 1]`です。

末尾の`ana`は、文字だけを見ると、位置1の`ana`と同じです。しかし、位置1のほうは「次のLMSまで」、位置3のほうは「テキストの末尾まで」です。末尾の先には、どの文字よりも小さい「何もない」が続くので、別のものとして小さい名前を付けます。

### 2. `cabacabac`

LMSの位置は1、3、5、7です。

| 順番 | LMSの位置 | LMS部分文字列 | 名前 |
|---|---|---|---|
| 0 | 1 | `aba` | 0 |
| 1 | 5 | `aba` | 0 |
| 2 | 7 | `ac`（末尾） | 1 |
| 3 | 3 | `aca` | 2 |

短い列は`[0, 2, 0, 1]`で、同じ名前があります。この列の接尾辞配列を求めると、LMSの順序は`[5, 1, 7, 3]`になります。

### 3. 列の長さを記録する

`tests/answers/sa_is_answers_test.cpp`

<!-- file: tests/answers/sa_is_answers_test.cpp -->
```cpp
// 再帰するたびの、列の長さ。
std::vector<std::size_t> reduced_sizes(std::string_view text) {
    std::vector<std::size_t> sizes{text.size()};
    std::vector<std::uint32_t> symbols = induced_sort::to_symbols(text);
    std::size_t kinds = 256;
    while (true) {
        const auto is_s = induced_sort::classify(symbols);
        const Positions lms = induced_sort::lms_positions(is_s);
        // 名前は、LMS部分文字列の順位と同じ順序になる。ここでは直接並べて求める。
        const Positions rough = induced_sort::induce(symbols, kinds, is_s, lms);
        std::vector<std::uint32_t> name(symbols.size());
        std::uint32_t names = 0;
        std::size_t previous = symbols.size();
        for (const std::uint32_t i : rough) {
            if (induced_sort::is_lms(is_s, i)) {
                if (previous != symbols.size() &&
                    !sa_is::same_lms_substring(symbols, is_s, previous, i)) {
                    ++names;
                }
                name[i] = names;
                previous = i;
            }
        }
        if (lms.empty() || names + 1 == lms.size()) {
            return sizes;
        }
        std::vector<std::uint32_t> reduced;
        for (const std::uint32_t i : lms) {
            reduced.push_back(name[i]);
        }
        symbols = reduced;
        kinds = names + 1;
        sizes.push_back(symbols.size());
    }
}
```

`mississippi`では、11、3と縮みました。2種類の文字からなる5,000文字のランダムな文字列でも、毎回半分以下になることを、テストで確かめています。

### 4. 文字のまま扱う

`Symbols`の代わりに、要素の型をテンプレート引数にした`std::span`を受け取ります。最初の1回で読むデータが4分の1になるので、長いテキストほど効果があると予想できます。時間は**未計測**です。

## 第22章 接尾辞オートマトン

### 1. `aab`

| 受け持つ部分文字列 | 終わる位置 | 最も長いものの長さ | リンク先 |
|---|---|---|---|
| （空） | 0から3まで | — | — |
| `a` | 1、2 | 1 | （空） |
| `aa` | 2 | 2 | `a` |
| `b`、`ab`、`aab` | 3 | 3 | （空） |

状態は4個です。`aa`の状態からリンクをたどると、どの状態も`b`で進めないので、すべてに矢印を引くだけで済みます。複製は要りません。

### 2. `aaba`

| 受け持つ部分文字列 | 終わる位置 | 最も長いものの長さ | リンク先 |
|---|---|---|---|
| （空） | 0から4まで | — | — |
| `a` | 1、2、4 | 1 | （空） |
| `aa` | 2 | 2 | `a` |
| `b`、`ab`、`aab` | 3 | 3 | （空） |
| `ba`、`aba`、`aaba` | 4 | 4 | `a` |

状態は5個です。`aab`の状態から矢印を引き、リンク先の空文字列の状態に着くと、`a`で進めます。進む先の`a`の状態は、長さ1を最長として受け持ち、空文字列よりちょうど1文字長いので、分ける必要はありません。リンク先を`a`の状態にするだけです。

### 3. 延ばしながら数える

`tests/answers/text_index_answers_test.cpp`

<!-- file: tests/answers/text_index_answers_test.cpp -->
```cpp
// textを1文字ずつ延ばしたときの、異なる部分文字列の数を順に返す。
std::vector<std::size_t> distinct_counts(std::string_view text) {
    suffix_automaton::Automaton automaton;
    std::vector<std::size_t> counts;
    for (const char c : text) {
        automaton.append(c);
        counts.push_back(static_cast<std::size_t>(automaton.count_distinct()));
    }
    return counts;
}
```

`abab`では、1、3、5、7と増えます。

このコードは、文字を加えるたびに、すべての状態を足し直しています。加えたときに増える数は、新しい状態の「最長の長さ − リンク先の最長の長さ」だけです。状態を分けても、部分文字列の総数は変わりません。`append`の中で足していけば、1回の手間を減らせます。

### 4. 256個の矢印を持つ

1つの状態が`256 × 4 = 1024`バイトになります。1 MiBのテキストで状態が150万個あれば、約1.5 GBです。1回の移動は速くなるはずですが、キャッシュに収まらない範囲を読むので、長いテキストで本当に速くなるかは、測らないと分かりません。時間は**未計測**です。

## 第23章 BWTとLF写像

### 1. `abab`

| 行 | 回転 | 最後の文字 |
|---|---|---|
| 0 | `$abab` | `b` |
| 1 | `ab$ab` | `b` |
| 2 | `abab$` | `$` |
| 3 | `b$aba` | `a` |
| 4 | `bab$a` | `a` |

BWTは`bb$aa`です。元に戻す手順は次のとおりです。

| 手順 | 行 | 取り出す文字 | 次の行（LF） | できた部分 |
|---|---|---|---|---|
| 1 | 0 | `b` | 3 | `b` |
| 2 | 3 | `a` | 1 | `ab` |
| 3 | 1 | `b` | 4 | `bab` |
| 4 | 4 | `a` | 2 | `abab` |

### 2. `omotta$`を戻す

最初の列は、文字を並べ替えた`$amoott`です。

| 手順 | 行 | 取り出す文字 | 次の行（LF） | できた部分 |
|---|---|---|---|---|
| 1 | 0 | `o` | 3 | `o` |
| 2 | 3 | `t` | 5 | `to` |
| 3 | 5 | `a` | 1 | `ato` |
| 4 | 1 | `m` | 2 | `mato` |
| 5 | 2 | `o` | 4 | `omato` |
| 6 | 4 | `t` | 6 | `tomato` |

答えは`tomato`です。

### 3. move-to-front

`tests/answers/text_index_answers_test.cpp`

<!-- file: tests/answers/text_index_answers_test.cpp -->
```cpp
// 最近使った文字ほど、小さい番号に変える。
std::string move_to_front(std::string_view text) {
    std::string order(256, '\0');
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = static_cast<char>(static_cast<unsigned char>(i));
    }
    std::string numbers;
    for (const char c : text) {
        const std::size_t i = order.find(c);
        numbers += static_cast<char>(static_cast<unsigned char>(i));
        std::rotate(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(i),
                    order.begin() + static_cast<std::ptrdiff_t>(i) + 1);
    }
    return numbers;
}
```

<!-- file: tests/answers/text_index_answers_test.cpp -->
```cpp
std::string undo_move_to_front(std::string_view numbers) {
    std::string order(256, '\0');
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = static_cast<char>(static_cast<unsigned char>(i));
    }
    std::string text;
    for (const char number : numbers) {
        const auto i = static_cast<std::ptrdiff_t>(to_index(number));
        text += order[to_index(number)];
        std::rotate(order.begin(), order.begin() + i, order.begin() + i + 1);
    }
    return text;
}
```

`std::rotate`は、範囲の要素を回転させる標準の関数です。ここでは、使った文字を先頭へ動かし、間の文字を1つずつ後ろへずらします。

BWTの後にこの変換を行うと、同じ文字の続きが`0`の続きになります。小さい番号ばかりになるので、短く表しやすくなります。

### 4. 自分のテキストで測る

`bwt::count_runs`で続きの数を数え、文字数を割ります。値は**未計測**です。文章やソースコードには決まった言い回しがあるので、ランダムなテキストよりは大きくなると予想できます。

## 第24章 FM-index

### 1. `nan`と`nab`

| 加えた文字 | ここまでのパターン | 始まり | 終わり | 行の数 |
|---|---|---|---|---|
| 最初 | （空） | 0 | 7 | 7 |
| `n` | `n` | 5 | 7 | 2 |
| `a` | `an` | 2 | 4 | 2 |
| `n` | `nan` | 6 | 7 | 1 |

`nan`は1回現れます。

| 加えた文字 | ここまでのパターン | 始まり | 終わり | 行の数 |
|---|---|---|---|---|
| 最初 | （空） | 0 | 7 | 7 |
| `b` | `b` | 4 | 5 | 1 |
| `a` | `ab` | 2 | 2 | 0 |

`nab`では、始まりと終わりが同じになったので、ここで終わりです。`nab`は現れません。

### 2. 位置を求める

5行目の最後の文字は`a`なので、LF写像で2行目へ移る。2行目の開始位置は3で、記録があります。1回戻ったので、答えは3 + 1 = 4です。

### 3. テキストを取り出す

範囲の**終わり**に対応する行が分かれば、LF写像で戻りながら、最後の文字を後ろから順に読めます。

足りないのは、「位置から行」を引く表です。いまの記録は「行から位置」だけです。位置が32の倍数の行の番号を、位置の順に並べた配列を加えます。範囲の終わりより後ろにある、最も近い32の倍数の行から始めれば、余分に戻る回数は最大31回です。

### 4. 2ビットで表す

最後の文字が、1文字1バイトから0.25バイトになります。この章のDNAでは、1文字あたり約1.38バイトだったので、約0.63バイトになる計算です。

個数を数えるには、64ビットの整数に32文字を入れ、目的の文字と一致する場所だけが1になるようにビット演算を行い、`std::popcount`で数えます。第10章のビット並列と同じ考え方です。時間は**未計測**です。

## 第25章 編集距離

### 1. `book`を`back`に変える

|  | （空） | `b` | `a` | `c` | `k` |
|---|---|---|---|---|---|
| （空） | 0 | 1 | 2 | 3 | 4 |
| `b` | 1 | 0 | 1 | 2 | 3 |
| `o` | 2 | 1 | 1 | 2 | 3 |
| `o` | 3 | 2 | 2 | 2 | 3 |
| `k` | 4 | 3 | 3 | 3 | 2 |

編集距離は2です。2文字目の`o`を`a`に、3文字目の`o`を`c`に置換します。

### 2. `flaw`を`lawn`に変える

|  | （空） | `l` | `a` | `w` | `n` |
|---|---|---|---|---|---|
| （空） | 0 | 1 | 2 | 3 | 4 |
| `f` | 1 | 1 | 2 | 3 | 4 |
| `l` | 2 | 1 | 2 | 3 | 4 |
| `a` | 3 | 2 | 1 | 2 | 3 |
| `w` | 4 | 3 | 2 | 1 | 2 |

右下から戻ると、`n`の挿入、`w`、`a`、`l`の一致、`f`の削除になります。25.1節と同じ手順です。

### 3. 対角線の近くだけを計算する

`i`行`j`列の値は、少なくとも`i`と`j`の差以上です。長さの差は、挿入か削除でしか埋められないからです。だから、差が`k`を超える場所を通る手順は、`k`回以内には終わりません。

`tests/answers/similar_answers_test.cpp`

<!-- file: tests/answers/similar_answers_test.cpp -->
```cpp
// 編集距離がlimit以下なら、その値を返す。表の対角線の近くだけを計算する。
std::optional<std::size_t> distance_within(std::string_view a, std::string_view b,
                                           std::size_t limit) {
    const std::size_t too_far = limit + 1;
    std::vector<std::size_t> row(b.size() + 1, too_far);
    for (std::size_t j = 0; j <= std::min(b.size(), limit); ++j) {
        row[j] = j;
    }
    if (a.size() > b.size() + limit) {
        return std::nullopt;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        const std::size_t first = i > limit ? i - limit : 1;
        const std::size_t last = std::min(b.size(), i + limit);
        if (first > last) {  // bが空のときだけ起きる。
            row[0] = i;
            continue;
        }
        std::size_t diagonal = row[first - 1];
        row[first - 1] = i <= limit ? i : too_far;  // 計算する範囲の、左隣。
        for (std::size_t j = first; j <= last; ++j) {
            const std::size_t replace = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
            diagonal = row[j];
            row[j] = std::min({replace, row[j] + 1, row[j - 1] + 1, too_far});
        }
    }
    const std::size_t result = row[b.size()];
    return result <= limit ? std::optional(result) : std::nullopt;
}
```

計算する場所は、1行につき最大`2k+1`個です。手間は、長いほうの長さを`n`として、`O(kn)`になります。計算しない場所は、`limit + 1`という「遠すぎる」値とみなします。

### 4. バイトとコードポイント

コードポイント単位では2、UTF-8のバイト単位では3です。`に`と`ば`、`ち`と`ん`の2文字が違います。UTF-8では、ひらがなは3バイトで、先頭のバイトが共通なので、1文字の違いが1回から2回の編集に数えられます。

関数の引数を`std::u32string_view`に変えれば、コードポイント単位になります。UTF-8からの変換は、第31章で作ります。

## 第26章 ビット並列による編集距離の高速化

### 1. `ab`と`cab`

最初は`plus`が`11`、`minus`が`00`、値は2です。

| 文字 | equal | diagonal | right_plus | right_minus | 最後の行の差 | 値 | 新しいplus | 新しいminus |
|---|---|---|---|---|---|---|---|---|
| `c` | `00` | `00` | `00` | `00` | 0 | 2 | `11` | `00` |
| `a` | `01` | `11` | `00` | `11` | -1 | 1 | `10` | `00` |
| `b` | `10` | `10` | `01` | `10` | -1 | 0 | `01` | `10` |

最後の値は0です。`ab`が、そのまま現れたからです。

### 2. 最も近い語

`tests/answers/similar_answers_test.cpp`

<!-- file: tests/answers/similar_answers_test.cpp -->
```cpp
// wordsのうち、queryに最も近い語を返す。同じ距離なら、先にあるものを選ぶ。
std::string_view suggest(const std::vector<std::string>& words,
                         std::string_view query) {
    const myers_bit_vector::Searcher searcher(query);
    return *std::ranges::min_element(
        words, {}, [&](const std::string& word) { return searcher.distance(word); });
}
```

`std::ranges::min_element`は、最も小さい要素の場所を返します。ここでは、語そのものではなく、語との距離で比べています。入力の前処理は1回だけです。`words`が空の場合は扱っていません。

実際の「もしかして」では、距離が遠すぎる候補を出さない工夫や、よく使われる語を優先する工夫も必要になります。

### 3. 途中で打ち切る

1文字読むと、一番下の行の値は最大で1しか減りません。残りが`r`文字なら、最後の値は、少なくとも「今の値 − r」です。これが`k`を超えたら、打ち切れます。

### 4. 表の並べ方

いまの並びは、ブロックごとに256文字分が続きます。1文字読むと、離れた場所を47か所読みます。文字ごとに、すべてのブロックの値を続けて並べれば、1文字分は続いた376バイトになります。英文なら、実際に使う文字は数十種類なので、読む範囲も小さくなります。速くなると予想できますが、時間は**未計測**です。

## 第27章 LCSと差分表示

### 1. `ABCA`から`BCB`

| 編集の回数 | 対角線ごとの、最も遠い場所 (x, y) |
|---|---|
| 0 | k=0: (0, 0) |
| 1 | k=-1: (0, 1)　k=1: (3, 2) |
| 2 | k=-2: (0, 2)　k=0: (3, 3)　k=2: (4, 2) |
| 3 | k=-3: (0, 3)　k=-1: (3, 4)　k=1: (4, 3) |

`(3, 4)`は、`BCB`の終わり（`y = 3`）を1つ越えています。下へ進む先に要素がなくても、番号の上では進めてしまうからです。その対角線から右下に着くことはないので、答えには影響しません。

編集は3回です。先頭の`A`を消し、`B`、`C`を残し、最後の`A`を消して`B`を入れます。

### 2. 2つの差分

```
 a           a
-b          +c
 c           b
+b          -c
 d           d
```

左は`b`を、右は`c`を動かした形です。どちらも2回の編集です。

### 3. 前後3行だけを表示する

差分を一度`std::vector<Edit>`で受け取り、変わった行の番号に印を付けます。印の前後3行にも「表示する」印を付け、印のない行が続くところを、`...`のような1行にまとめます。`git diff`では、省いた場所に`@@ -10,7 +10,8 @@`のような行番号も書きます。

気を付けるのは、変更が近いときです。前の変更の「後ろ3行」と、次の変更の「前3行」が重なっても、同じ行を2回表示してはいけません。印を付ける方法なら、重なっても1回だけ表示されます。

### 4. 先頭と末尾を取り除く

この章の入力では、変えた行の1つ目が、必ず先頭（0番目）にあります。

- 1行だけを変えた場合：末尾から999行が一致するので、残りは1行になる。大きく速くなる
- 10行を変えた場合：変えた行は、0、100、…、900番目にある。末尾の99行しか取り除けないので、表の大きさは約0.81倍で、あまり変わらない

変更が1か所にまとまっているほど効果があります。時間は**未計測**です。

## 第29章 Thompson NFA

### 1. `(a|b)a+`のNFA

入口は状態5です。

| 状態 | 種類 | next | other |
|---|---|---|---|
| 0 | 一致 |  |  |
| 1 | 分かれ道 | 2 | 0 |
| 2 | `a`を読む | 1 |  |
| 3 | `b`を読む | 2 |  |
| 4 | `a`を読む | 2 |  |
| 5 | 分かれ道 | 4 | 3 |

番号の付き方は、作る順序で変わります。つながり方が同じなら正解です。

### 2. `bcaa`を調べる

| 読んだ文字数 | 読んだ文字 | いまいる状態 |  |
|---|---|---|---|
| 0 | （開始） | 3、4 |  |
| 1 | `b` | 2、3、4 |  |
| 2 | `c` | 3、4 |  |
| 3 | `a` | 2、3、4 |  |
| 4 | `a` | 0、2、3、4 | 一致 |

`b`の後の`c`で、進める状態がなくなり、入口だけに戻ります。その後の`aa`は、最初の`a`が`(a|b)`に、次の`a`が`a+`に一致します。

### 3. すべての一致

`tests/answers/regex_answers_test.cpp`

<!-- file: tests/answers/regex_answers_test.cpp -->
```cpp
// 重ならない一致を、左から順にすべて返す。
std::vector<std::string_view> find_all(const regex::NfaMatcher& matcher,
                                       std::string_view text) {
    std::vector<std::string_view> found;
    while (const auto match = matcher.find(text)) {
        found.push_back(text.substr(match->begin, match->end - match->begin));
        // 空の一致なら、1文字進めないと、同じ場所で止まってしまう。
        const std::size_t next = match->end + (match->begin == match->end ? 1 : 0);
        if (next > text.size()) {
            break;
        }
        text.remove_prefix(next);
    }
    return found;
}
```

空の一致なら、次の位置を1つ進めます。`text`の先頭を削っていくので、`^`を含むパターンでは、2回目以降も先頭とみなされてしまいます。正しく扱うには、`find`に「どこから探すか」を渡せるようにします。

### 4. 状態の数と時間

予想を立てるときは、状態の総数ではなく、**同時にいる状態の数**を考えます。英文では、ほとんどの位置で、最初の1文字が一致しません。それでも、入口の分かれ道をたどって、選択肢の数だけ状態を加えます。29.8節の表でも、選択肢が3つのパターンは、文字だけのパターンの約2倍の時間でした。2つと7つの時間は**未計測**です。

## 第28章 構文解析

### 1. `(a|b)+c?`の構文木

`(concat (plus (alternate a b)) (optional c))`です。括弧そのもののノードはありません。まとまりは、木の形で表されます。

### 2. 正しいパターン

- `a|`は正しい。`a`か空文字列
- `()`は正しい。空文字列
- `a|*`は誤り。位置2に、繰り返す対象のない`*`がある
- `[a`は誤り。終わりの位置2まで読んでも、`]`がない

### 3. `\D`

`escape`に、次の場合を加えます。

```cpp
case 'D':
    return ~byte_range('0', '9');
```

`~`で、集合に含まれるかどうかが、256種類すべてについて逆になります。この場合、`あ`の3バイトも、それぞれが「数字以外の1バイト」に数えられます。

### 4. 回数を指定した繰り返し

`tests/answers/regex_answers_test.cpp`

<!-- file: tests/answers/regex_answers_test.cpp -->
```cpp
// nodeをleast回以上、most回以下繰り返す構文木を作る。
Node repeat(const Node& node, std::size_t least, std::size_t most) {
    Node result{Kind::concat, {}, {}};
    for (std::size_t i = 0; i < least; ++i) {
        result.children.push_back(node);
    }
    for (std::size_t i = least; i < most; ++i) {
        result.children.push_back({Kind::optional, {}, {node}});
    }
    return result;
}
```

`x{2,4}`は、`x x x? x?`と同じです。記法を増やすときは、新しい種類のノードを加える前に、**いまある種類の組み合わせで表せないか**を考えます。検索する側のコードを変えずに済みます。

ただし、`(x{1000}){1000}`のように書かれると、木が100万倍に膨らみます。回数にも上限が必要です。

## 第30章 DFAの遅延構築

### 1. `a[ab]b`のDFA

NFAの状態は、入口が3（`a`を読む）、次が2（`a`か`b`を読む）、その次が1（`b`を読む）、一致が0とします。

| 番号 | 状態の集まり | `a` | `b` | ほか | 一致 |
|---|---|---|---|---|---|
| 0 | {3} | 1 | 0 | 0 |  |
| 1 | {2、3} | 2 | 3 | 0 |  |
| 2 | {1、2、3} | 2 | 4 | 0 |  |
| 3 | {1、3} | 1 | 5 | 0 |  |
| 4 | {0、1、3} | 1 | 5 | 0 | はい |
| 5 | {0、3} | 1 | 0 | 0 | はい |

### 2. 確認を消すと

上限に達して捨てた後、`now`の番号には、別の状態が入っているか、まだ何も入っていません。そこに行き先を書き込むと、別の状態が間違った場所へ進むようになり、誤った答えを返します。まだ何もない番号なら、範囲外への書き込みになります。

### 3. 同じ扱いになるバイト

`tests/answers/regex_answers_test.cpp`

<!-- file: tests/answers/regex_answers_test.cpp -->
```cpp
// どの集合でも同じ扱いになるバイトを、1つの組と数える。
std::size_t count_byte_classes(const Node& root) {
    const regex::Nfa nfa = regex::NfaBuilder::build(root);
    std::set<std::vector<bool>> classes;
    for (std::size_t byte = 0; byte < 256; ++byte) {
        std::vector<bool> row;
        for (const regex::State& state : nfa.states) {
            row.push_back(state.set[byte]);
        }
        classes.insert(row);
    }
    return classes.size();
}
```

`[a-z]+[0-9]`では、英小文字、数字、それ以外の3種類です。

### 4. 表の大きさと時間

表は、状態1つにつき256個から、種類の数にまで減ります。3種類なら、約85分の1です。一方、1文字ごとに「バイトから種類の番号を引く」手間が1回増えます。

表がキャッシュに収まらないほど状態が多いパターンでは速くなり、少ないパターンでは少し遅くなると予想できます。時間は**未計測**です。

## 第31章 UTF-8の検証とデコード

### 1. `あ`

0x3042は、2進数で`0011 000001 000010`です。3バイトの形に入れると、`11100011 10000001 10000010`、つまり`E3 81 82`です。

### 2. 正しいか

| 列 | 結果 |
|---|---|
| `F0 9F 98` | 正しくない。4バイトの文字が途中で終わっている。U+FFFDは1個 |
| `ED 9F BF` | 正しい。U+D7FF。サロゲートの直前の番号 |
| `C1 81` | 正しくない。C1は先頭に使えず、81も先頭にならない。U+FFFDは2個 |
| `61 80 62` | 正しくない。80は先頭にならない。`a`、U+FFFD、`b`となり、1個 |

### 3. 文字の途中で切らない

`tests/answers/text_answers_test.cpp`

<!-- file: tests/answers/text_answers_test.cpp -->
```cpp
// max_bytes以下で、文字の途中にならない、最も長い先頭部分を返す。
// textは、正しいUTF-8であること。
std::string_view truncate(std::string_view text, std::size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return text;
    }
    std::size_t end = max_bytes;
    // 2バイト目以降（10xxxxxx）を指している間、前へ戻る。
    while (end > 0 && (to_index(text[end]) & 0xC0) == 0x80) {
        --end;
    }
    return text.substr(0, end);
}
```

戻るのは、最大でも3バイトです。ただし、`か`と結合用の濁点の間や、絵文字の途中では切れてしまいます。次の章の練習問題で、もう一度考えます。

### 4. 3バイトの近道

E1からECまでと、EE、EFで始まる文字は、2バイト目と3バイト目が80〜BFならば正しいので、範囲を変える処理を省けます。ひらがなとカタカナはE3、漢字の多くはE4からE9で始まるので、ほとんどがこの近道を通ります。

`decode_one`がインラインに展開されていれば、差は小さいかもしれません。時間は**未計測**です。

## 第32章 正規化、大文字小文字、書記素クラスター

### 1. NFCに直す

`が`（U+304C）、`ぱ`（U+3071）、`A`の3つです。書記素クラスターは、直す前も後も3つです。

### 2. 国旗の間

`🇫🇷🇵🇱`は、F、R、P、Lに当たる4つのコードポイントです。バイトのまま探すと、2番目と3番目のRとPが、続いて並んでいるので一致します。しかし、画面ではフランスとポーランドの国旗の境目です。`find_text`は、前から2つずつ組にするので、一致しません。32.7節のテストで確かめています。

### 3. 見た目の文字で扱う

`tests/answers/text_answers_test.cpp`

<!-- file: tests/answers/text_answers_test.cpp -->
```cpp
// 書記素クラスターの数で、先頭のcount個を返す。
std::string_view first_graphemes(std::string_view text, std::size_t count) {
    const auto clusters = unicode::split_graphemes(text);
    if (count >= clusters.size()) {
        return text;
    }
    return text.substr(0, clusters[count].data() - text.data());
}
```

<!-- file: tests/answers/text_answers_test.cpp -->
```cpp
// 書記素クラスターの順序を逆にする。
std::string reverse_text(std::string_view text) {
    std::string result;
    for (const std::string_view cluster : unicode::split_graphemes(text)) {
        result.insert(0, cluster);
    }
    return result;
}
```

`reverse_text`は、先頭に挿入するたびに全体をずらすので、長いテキストでは`O(n²)`になります。短い文字列のための書き方です。

### 4. ASCIIの近道

ASCIIの文字は、分けられず、結合文字でもありません。だから、すべてがASCIIなら、答えは入力と同じです。`utf8::find_invalid`と同じように、8バイトずつ調べられます。

第31章の計測では、英文1 MiBをASCIIかどうか調べながら検証するのに、約0.04ミリ秒でした。調べる手間はこれに近く、コピーの手間が加わる程度だと予想できます。時間は**未計測**です。

ASCIIと日本語が混ざったテキストにも使うには、ASCIIが続く部分だけを飛ばします。ただし、**最後の1文字は飛ばせません**。次に結合文字が来れば、まとめる必要があるからです。

## 第33章 minigrepを作る

### 1. `-v`

`tests/answers/minigrep_answers_test.cpp`

<!-- file: tests/answers/minigrep_answers_test.cpp -->
```cpp
// 一致しない行をvisitに渡す。
template <class Visit>
void grep_inverted(std::string_view text, minigrep::Matcher& matcher, Visit visit) {
    std::size_t number = 1;
    for (std::size_t at = 0; at < text.size(); ++number) {
        const minigrep::Line line = minigrep::line_at(text, at);
        if (!minigrep::matches(matcher, line.text)) {
            visit(number, line.text);
        }
        at = line.next;
    }
}
```

次の章の「候補のある行だけを調べる」方法は使えません。候補のない行こそ、表示しなければならないからです。

### 2. フォルダーの中を調べる

<!-- file: tests/answers/minigrep_answers_test.cpp -->
```cpp
// nameがフォルダーなら、その下のすべてのファイルを、名前の順に返す。
std::vector<std::string> expand(const std::string& name) {
    if (!std::filesystem::is_directory(name)) {
        return {name};
    }
    std::vector<std::string> files;
    const auto skip = std::filesystem::directory_options::skip_permission_denied;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator(name, skip)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path().string());
        }
    }
    std::ranges::sort(files);
    return files;
}
```

`std::filesystem::recursive_directory_iterator`は、下のフォルダーまで順に調べます。順序は決まっていないので、名前の順に並べ替えました。`skip_permission_denied`は、開く権限のないフォルダーを、例外を投げずに飛ばす指定です。

実際に使うには、`.git`やビルドの出力先を除く規則も必要になります。

### 3. 含まれるパターン

`a`だけを残します。`ab`を含む行は、必ず`a`も含むからです。行を選ぶだけなら、短いほうで足ります。一致した場所に色を付けるような機能では、両方が必要になります。

### 4. 少ないパターン

第15章の計測では、8個までなら`find`の繰り返しのほうが速かったので、2つか3つでも速くなると予想できます。ただし、これはテキスト全体に対する計測です。1行ずつ呼ぶ場合は、行ごとの呼び出しの手間が、パターンの数だけ増えます。時間は**未計測**です。

## 第34章 minigrepを計測して速くする

### 1. 必ず現れる文字列

| パターン | 答え |
|---|---|
| `ab+cd?e` | `a`、`b`、`c`、`e`のどれも必ず現れる。`required_literal`は、最初に見つけた最も長いもの、`a`を返す |
| `(foo\|bar)baz` | `baz` |
| `a.b.c` | `a`、`b`、`c`はどれも同じ長さなので、最初の`a` |
| `(abc)?` | 空。現れないかもしれない |

`ab+`には、必ず`ab`が含まれます。`+`の中の先頭と、その前の文字をつなげられるように直せば、もっと長い文字列を取り出せます。

### 2. 選択から取り出す

すべての選択肢に共通して含まれる文字列があれば、それが使えます。`foo|foobar`なら`foo`です。共通するものがなければ、選択肢ごとに1つずつ取り出し、Aho-Corasick法で「どれか1つ」を探す方法があります。`Sunday|Monday`なら、`Sunday`と`Monday`の2つです。どれか1つの選択肢からでも取り出せなければ、候補を絞ることはできません。

### 3. 切り替える

候補が見つかった行の割合を数えます。たとえば、最初の1,000行のうち、半分以上が候補なら、残りを`grep_by_line`で調べます。どちらの方法も、行の始まりから再開できるので、途中で切り替えても結果は変わりません。

どの割合で切り替えるのがよいかは、測らなければ分かりません（**未計測**）。34.5節の差は2倍未満だったので、コードを増やす価値があるかどうかも、考える必要があります。

### 4. 自分で測る

```powershell
Measure-Command { .\out\release\apps\minigrep\minigrep.exe -c midnight 大きなファイル.txt }
```

この方法では、プログラムの起動の時間も含まれます。ファイルが小さいと、起動の時間がほとんどを占めます。また、1回目は、ディスクから読む時間が含まれることがあります。何回か測り、1回目とそれ以降を分けて見てください。結果は環境によって違うので、ここには載せていません。
