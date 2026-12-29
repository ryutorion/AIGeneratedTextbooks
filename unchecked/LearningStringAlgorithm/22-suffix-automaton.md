# 第22章 接尾辞オートマトン

第18章から第21章の接尾辞配列には、弱点があります。テキストの末尾に1文字加えるだけで、作り直しになることです。

ログのように、**文字が次々に届くテキスト**を考えます。届くたびに、「この文字列は、これまでに現れたか」と聞かれます。

第14章のトライを思い出してください。すべての接尾辞をトライに入れれば、どの部分文字列も、根からたどれます。しかし、長さ`n`のテキストの接尾辞は合計約`n²/2`文字あり、ノードの数もそれに近くなることがあります。

この章では、**同じ役割の部分文字列を1つの状態にまとめ**、状態を最大でも約`2n`個に抑えます。しかも、1文字ずつ育てられます。

章を終えると、次のことができるようになります。

- 終わる位置が同じ部分文字列を、1つの状態にまとめる理由を説明できる
- 状態の複製が必要になる場面を、手で追える
- 異なる部分文字列の数と、2つの文字列に共通する最長の部分を求められる

## 22.1 終わる位置でまとめる

ある部分文字列が、テキストのどこで**終わるか**を調べます。`abb`で、文字の後ろの位置を1、2、3とします。

| 受け持つ部分文字列 | 終わる位置 | 最も長いものの長さ | リンク先 |
|---|---|---|---|
| （空） | 0から3まで | — | — |
| `a` | 1 | 1 | （空） |
| `b` | 2、3 | 1 | （空） |
| `ab` | 2 | 2 | `b` |
| `bb`、`abb` | 3 | 3 | `b` |

`ab`と`b`は、似ていますが、終わる位置が違います。`b`は2と3で終わり、`ab`は2だけです。

一方、`abb`と`bb`は、どちらも3だけで終わります。この後に文字が続くとき、`abb`の続きと`bb`の続きは、必ず同じです。区別する必要がないので、1つの**状態**にまとめます。終わる位置の集合は**endpos**と呼ばれます。

まとめたものには、2つの性質があります。

1. **1つの状態の部分文字列は、互いに接尾辞の関係にある。** 長さは、1つずつ違う連続した値になる
2. **短くしていくと、別の状態に移る。** 先頭の文字を捨てると、現れる場所が増えるからである。移る先を**リンク（suffix link）**と呼ぶ

表では、`abb`から短くすると`bb`、次は`b`です。`b`は終わる位置が違うので、ここで別の状態に移ります。

第15章の失敗リンクも、「先頭を捨てた、より短い接尾辞」への移動でした。考え方は同じです。

### 状態が少ない理由

リンクをたどると、いつかは空文字列の状態に着くので、リンクは木を作ります。2つの状態の終わる位置の集合は、**重ならないか、一方が他方を含むか**のどちらかです。同じ位置で終わる2つの部分文字列は、短いほうが長いほうの接尾辞だからです。

`n`個の位置を、重ならないように分けていく木なので、ノードは`2n`個を超えません。この性質と作り方は、Blumerたちが1985年の論文で発表しています［1］。

## 22.2 1文字ずつ育てる

テキストの末尾に文字`c`を加えます。新しくできるのは、`c`で終わる部分文字列です。

1. テキスト全体を受け持つ、新しい状態を作る
2. 1つ前の「テキスト全体」の状態から、リンクをたどる。`c`で進めない状態があれば、新しい状態への矢印を引く
3. `c`で進める状態に出会ったら、止まる。それより短いものは、すでに現れたことがある

`ab`までできたところを見ます。

| 受け持つ部分文字列 | 終わる位置 | 最も長いものの長さ | リンク先 |
|---|---|---|---|
| （空） | 0から2まで | — | — |
| `a` | 1 | 1 | （空） |
| `b`、`ab` | 2 | 2 | （空） |

ここへ`b`を加えます。1つ前の全体は`ab`の状態です。

- `ab`の状態からは、`b`で進めない。矢印を引く
- リンク先の、空文字列の状態からは、`b`で進める。進む先は、`ab`と`b`を受け持つ状態である

ここで困ったことが起きます。`b`は、新しい位置3でも終わるようになりました。しかし、`ab`は、位置2だけです。**1つの状態にいた2つが、別の終わる位置を持つようになった**のです。

そこで、状態を2つに分けます。

- もとの状態は、長いほうの`ab`だけを受け持つ
- **複製（clone）**を作り、短いほうの`b`を受け持たせる。矢印は、もとの状態から写す
- 空文字列の状態から`b`で進む矢印を、複製へ付け替える

`ab`と新しい状態のリンク先は、どちらも複製になります。結果は、22.1節の表と同じ5つの状態です。

分けなくてよいのは、進む先の状態が、ちょうど1文字長いものを最長として受け持つときです。その状態のすべての部分文字列が、新しい位置でも終わるからです。

## 22.3 コード

`include/stralgo/suffix_automaton.hpp`

<!-- file: include/stralgo/suffix_automaton.hpp -->
```cpp
    struct State {
        std::vector<Transition> next;  // 文字の順に並べる。
        StateId link = 0;
        std::uint32_t length = 0;  // この状態で終わる、最も長い部分文字列の長さ。
        bool is_clone = false;
    };
```

`next`は、文字の順に並べた矢印の一覧です。第14章の`SortedChildren`と同じ考え方ですが、付け替えができるように、ここで作り直しました。

<!-- file: include/stralgo/suffix_automaton.hpp -->
```cpp
    // テキストの末尾に1文字を加える。
    void append(char c) {
        const StateId current = add_state({{}, 0, states_[last_].length + 1, false});
        // 後ろから順に、cで進めない状態から、新しい状態への矢印を引く。
        std::optional<StateId> p = last_;
        while (p && !target(*p, c)) {
            set_target(*p, c, current);
            p = parent(*p);
        }
        if (p) {
            const StateId q = *target(*p, c);
            if (states_[q].length == states_[*p].length + 1) {
                states_[current].link = q;
            } else {
                states_[current].link = split(*p, c, q);
            }
        }
        last_ = current;
    }
```

`std::optional`は、値がないことを表せる型です。最初の状態にはリンク先がないので、`parent`は値なしを返し、`while`が終わります。

<!-- file: include/stralgo/suffix_automaton.hpp -->
```cpp
    // 状態qから、短い部分文字列だけを受け持つ複製を作り、その番号を返す。
    StateId split(StateId p, char c, StateId q) {
        State clone = states_[q];
        clone.length = states_[p].length + 1;
        clone.is_clone = true;
        const StateId id = add_state(std::move(clone));
        states_[q].link = id;
        std::optional<StateId> from = p;
        while (from && target(*from, c) == q) {
            set_target(*from, c, id);
            from = parent(*from);
        }
        return id;
    }
```

付け替えるのは、複製が受け持つ長さに対応する、短い側の状態だけです。長い側から来る矢印は、もとの状態を指したままにします。

**手間。** 矢印を1本加えるか、付け替えるかの繰り返しです。加える矢印は、全体で約`3n`本までです。付け替えも、全体で文字数に比例する回数に収まることが知られています［1］。ただし、この章のコードは、矢印を並べた配列から二分探索するので、文字の種類の数に応じた手間が加わります。

## 22.4 できることを増やす

### 異なる部分文字列を数える

どの部分文字列も、ちょうど1つの状態に入っています。状態が受け持つ個数は、最長の長さから、リンク先の最長の長さを引いた値です。

<!-- file: include/stralgo/suffix_automaton.hpp -->
```cpp
    // 空文字列を除いた、異なる部分文字列の数。
    std::uint64_t count_distinct() const {
        std::uint64_t count = 0;
        for (std::size_t i = 1; i < states_.size(); ++i) {
            count += states_[i].length - states_[states_[i].link].length;
        }
        return count;
    }
```

第19章では、同じ答えをLCP配列から求めました。

### 共通する最長の部分文字列

2つの文字列に共通する、最も長い部分を探します。一方からオートマトンを作り、もう一方を1文字ずつ読みます。

<!-- file: include/stralgo/suffix_automaton.hpp -->
```cpp
    // otherの部分文字列のうち、テキストにも現れる最も長いものを返す。
    std::string_view longest_common_substring(std::string_view other) const {
        StateId state = 0;
        std::size_t length = 0;
        std::size_t best = 0;
        std::size_t best_end = 0;
        for (std::size_t i = 0; i < other.size(); ++i) {
            // 進めなければ、先頭の文字を捨てて、短い接尾辞に切り替える。
            while (state != 0 && !target(state, other[i])) {
                state = states_[state].link;
                length = states_[state].length;
            }
            if (const auto next = target(state, other[i])) {
                state = *next;
                ++length;
            }
            if (length > best) {
                best = length;
                best_end = i + 1;
            }
        }
        return other.substr(best_end - best, best);
    }
```

進めなくなったら、リンクをたどって、先頭の文字を捨てます。Aho-Corasick法と同じ動きです。読む文字列の長さに比例する手間で終わります。

## 22.5 テストする

短い文字列なら、すべての部分文字列を並べられます。`std::map`に入れた出現回数と、オートマトンの答えを、1つ残らず比べます。状態と矢印の数が上限を超えないことも確かめます。

`tests/suffix_automaton_test.cpp`

<!-- file: tests/suffix_automaton_test.cpp -->
```cpp
// 状態は2n個以下、矢印は3n本以下。
TEST(SuffixAutomaton, StaysSmall) {
    std::mt19937 engine(20261229);
    for (const std::string& text :
         {std::string(1000, 'a'), 'a' + std::string(999, 'b'),
          random_text(engine, 1000, "ab"), random_text(engine, 1000, "abcdefgh")}) {
        const Automaton automaton(text);
        EXPECT_LE(automaton.state_count(), 2 * text.size());
        EXPECT_LE(automaton.transition_count(), 3 * text.size());
    }
}
```

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 気づいたテスト |
|---|---|
| 状態を分けない | 3つのテスト |
| 複製の長さを、もとの状態と同じにする | すべてのテスト |
| もとの状態のリンク先を、複製に変えない | 3つのテスト |
| 矢印を付け替えない | `MatchesAllSubstrings`など3つ |
| 矢印を1本だけ付け替える | `MatchesAllSubstrings`、`LongestCommonSubstring` |
| 複製も、出現回数に数える | `MatchesAllSubstrings`だけ |
| 短い接尾辞に切り替えたとき、長さを直さない | `LongestCommonSubstring`だけ |

## 22.6 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[22-suffix-automaton.json](../bench/results/22-suffix-automaton.json)にあります。

テキストは、すべて1 MiBです。

### 作る時間と大きさ

接尾辞配列はSA-ISで作り、大きさにはテキストも含めました。

<!-- bench: 22-suffix-automaton.json ms index_build/{c}/{r} english,japanese,dna,random4,random256 suffix_array,automaton -->
| テキスト | 接尾辞配列（ms） | オートマトン（ms） |
|---|---|---|
| 英文 | 28.3（5.4%） | 126（2.7%） |
| 日本語文 | 28.9（6.7%） | 130（1.8%） |
| DNA | 44.4（5.2%） | 384（3.4%） |
| 4種類のランダム | 43.2（2.3%） | 448（4.3%） |
| 256種類のランダム | 45.5（1.7%） | 277（4.1%） |

<!-- bench: 22-suffix-automaton.json ns index_build/{c}/{r} english,japanese,dna,random4,random256 suffix_array@bytes,automaton@bytes -->
| テキスト | 接尾辞配列（1文字あたりのバイト数） | オートマトン（同） |
|---|---|---|
| 英文 | 5.00 | 75.9 |
| 日本語文 | 5.00 | 81.4 |
| DNA | 5.00 | 87.0 |
| 4種類のランダム | 5.00 | 85.3 |
| 256種類のランダム | 5.00 | 60.5 |

**事実。** オートマトンは、作る時間が約4倍から約10倍、大きさが約12倍から約17倍になりました。1 MiBのテキストに、60 MBから90 MBほど使います。メモリーを確保するための管理情報は、この値に含みません。

### 出現回数を調べる

どちらも、索引を作った後の時間です。オートマトンの出現回数は、前もって数えてあります。単位はナノ秒です。

<!-- bench: 22-suffix-automaton.json ns index_count/{c}/{r} english/4,english/16,english/64,dna/4,dna/16,dna/64 suffix_array,automaton -->
| テキスト、パターン長 | 接尾辞配列 | オートマトン |
|---|---|---|
| 英文、4 | 148（1.7%） | 10.6（3.2%） |
| 英文、16 | 148（1.6%） | 27.5（1.4%） |
| 英文、64 | 157（1.0%） | 165（0.9%） |
| DNA、4 | 153（3.5%） | 8.16（2.5%） |
| DNA、16 | 108（6.1%） | 29.5（2.9%） |
| DNA、64 | 104（2.4%） | 148（4.5%） |

**事実。** 長さ4と16のパターンでは、オートマトンが約4倍から約19倍速くなりました。長さ64では、差は2倍未満です。

オートマトンの手間は、パターンの長さだけで決まり、テキストの長さによりません。接尾辞配列は、二分探索の回数が決まっているので、パターンが長くなっても時間があまり変わりませんでした。

## 22.7 いつ使うのか

使うとよいのは、次のような場面です。

- テキストが少しずつ延び、その途中でも問い合わせに答えたい
- 2つの文字列に共通する最長の部分を探す
- 短いパターンを、非常に多くの回数調べる。メモリーには余裕がある

向かないのは、次のような場面です。

- テキストが数百MBある。この章のコードでは、数十GBのメモリーが必要になる
- テキストが変わらず、大きさを抑えたい。接尾辞配列か、第24章のFM-indexがよい
- 古い文字を先頭から捨てたい。接尾辞オートマトンは、末尾に加えることしかできない

## まとめ

- 終わる位置が同じ部分文字列を、1つの状態にまとめる
- 新しい文字で終わる位置が食い違ったら、状態を複製して分ける
- 状態は約`2n`個、矢印は約`3n`本まで。1文字ずつ育てられる
- 短いパターンの検索は速いが、メモリーを多く使う

次の第23章と第24章では、反対に、索引を**元のテキストに近い大きさ**まで小さくします。最初に、接尾辞配列から作る不思議な並べ替え、BWTを学びます。

## 練習問題

1. **（手で追う）** `aa`に`b`を加えるとき、`aab`の状態の表を、22.1節の形で書いてください。複製は必要でしょうか。
2. **（手で追う）** 続けて`a`を加え、`aaba`にします。複製は必要でしょうか。
3. **（コードを変える）** 文字列を1文字ずつ延ばし、そのたびに、異なる部分文字列の数を記録してください。
4. **（計測して考える）** 第14章の`ArrayChildren`のように、状態ごとに256個の矢印を持つと、時間と大きさはどう変わるでしょうか。

解答例は[巻末](answers.md#第22章-接尾辞オートマトン)にあります。

## 参考文献

1. A. Blumer, J. Blumer, D. Haussler, A. Ehrenfeucht, M. T. Chen, J. Seiferas. "The Smallest Automaton Recognizing the Subwords of a Text". *Theoretical Computer Science*, 40:31–55, 1985. <https://doi.org/10.1016/0304-3975(85)90157-4>
