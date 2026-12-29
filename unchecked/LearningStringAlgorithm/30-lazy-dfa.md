# 第30章 DFAの遅延構築

前章のNFAは、どんなパターンでも`O(nm)`で終わります。しかし、1文字読むたびに状態の一覧を作り直すので、1 MiBの英文から探すのに約10ミリ秒かかりました。

もう一度、`ab*c`の表を見てみます。`b`を何度読んでも、「いまいる状態」は`{1、3、4}`のままでした。**同じ集まりから、同じ文字を読めば、次の集まりも必ず同じ**です。それなら、一度計算した結果を覚えておけば、2回目からは表を引くだけで済みます。

章を終えると、次のことができるようになります。

- 状態の集まりに番号を付けて、1文字を表引き1回で進められる
- 必要になった状態だけを作る理由を、状態の数から説明できる
- 覚える量に上限を設け、超えても正しく動き続けるようにできる

## 30.1 集まりを1つの状態とみなす

NFAの状態の**集まり**に番号を付け、1つの状態と考えます。すると、1文字で進む先は、必ず1つに決まります。進む先が1つに決まるオートマトンを、**決定性有限オートマトン（DFA）**と呼びます。第15章のAho-Corasick法のオートマトンも、その1つでした。

NFAとDFAで、表せるパターンの範囲は変わりません。どんなNFAも、集まりを状態とみなせばDFAにできることは、RabinとScottが1959年の論文で示しました［1］。

`ab*c`のDFAは、次の3個の状態になります。集まりの中の数字は、前章のNFAの状態です。

| 番号 | 状態の集まり | `a` | `b` | `c` | ほか | 一致 |
|---|---|---|---|---|---|---|
| 0 | {4} | 1 | 0 | 0 | 0 |  |
| 1 | {1、3、4} | 1 | 1 | 2 | 0 |  |
| 2 | {0、4} | 1 | 0 | 0 | 0 | はい |

NFAの状態0（一致）を含む集まりが、DFAでも「一致」の状態です。

## 30.2 先に全部を作らない理由

すべての状態を先に作っておけば、探すときは表を引くだけです。しかし、集まりの種類は、NFAの状態が`m`個なら、最大で`2^m`通りあります。

実際に増える例があります。`a[ab]c`、`a[ab][ab]c`のように、`a`の後に`[ab]`を`k`個並べます。`a`がどこにあったかを、直前の`k + 1`文字分だけ覚えておかなければならないので、`a`と`b`だけのテキストでも、`2^(k+1)`個の状態に分かれます。`k = 12`なら8,192個、`k = 30`なら約21億個です。

けれども、テキストが100万文字なら、通る状態は、どんなに多くても100万個あまりです。英文から単語を探すような普通の検索では、数個から数十個しか通りません。

そこで、**初めて通るときに作り、覚えておく**ことにします。必要になるまで仕事を遅らせることから、**遅延構築**と呼びます。

## 30.3 手で追う

`xabbabbc`から`ab*c`を探します。最初の状態は、番号0、集まりは`{4}`です。

| 読んだ文字数 | 読んだ文字 | 前の番号 | 進み方 | 状態の集まり | 次の番号 |
|---|---|---|---|---|---|
| 1 | `x` | 0 | NFAで計算する | {4} | 0 |
| 2 | `a` | 0 | NFAで計算する | {1、3、4} | 1（新しい） |
| 3 | `b` | 1 | NFAで計算する | {1、3、4} | 1 |
| 4 | `b` | 1 | 表を引く | {1、3、4} | 1 |
| 5 | `a` | 1 | NFAで計算する | {1、3、4} | 1 |
| 6 | `b` | 1 | 表を引く | {1、3、4} | 1 |
| 7 | `b` | 1 | 表を引く | {1、3、4} | 1 |
| 8 | `c` | 1 | NFAで計算する | {0、4} | 2（新しい） |

8文字のうち、NFAの計算をしたのは5回で、残りの3回は表を引くだけで済みました。テキストが長くなるほど、表を引くだけの割合が増えます。

## 30.4 探す

`include/stralgo/regex_dfa.hpp`

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    // textのどこかに一致すれば、trueを返す。覚えた状態は、次の呼び出しでも使う。
    bool is_match(std::string_view text) {
        if (text.empty()) {
            return contains_match(closure({nfa_.start}, true, true));
        }
        if (sets_.empty()) {
            add(closure({nfa_.start}, true, false));  // 最初の状態は、必ず0番。
        }
        StateId now = 0;
        for (const char c : text) {
            if (infos_[now].is_match) {
                return true;
            }
            if (infos_[now].is_dead) {
                return false;
            }
            const std::size_t byte = to_index(c);
            const StateId next = transitions_[now * 256 + byte];
            now = next != unknown ? next : make_transition(now, byte);
        }
        return infos_[now].is_match || infos_[now].is_match_at_end;
    }
```

普段の処理は、`transitions_`を1回読むだけです。`unknown`のときだけ、`make_transition`を呼びます。

状態ごとに、次の3つを覚えておきます。

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    struct Info {
        bool is_match;         // すでに一致している。
        bool is_match_at_end;  // ここでテキストが終われば、一致する。
        bool is_dead;          // この先、一致することはない。
    };
```

`is_dead`は、集まりが空の状態です。`^abc`のように先頭でしか一致しないパターンでは、途中で外れたら、残りを読まずに終われます。

次の状態を作る関数は、前章の1文字分の処理とほぼ同じです。

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    // nowからbyteを読んだ先を求め、覚えておく。
    StateId make_transition(StateId now, std::size_t byte) {
        // どの位置からも始められるように、最初の状態を必ず加える。
        StateSet targets{nfa_.start};
        for (const StateId id : sets_[now]) {
            const State& state = nfa_.states[id];
            if (state.step == Step::bytes && state.set[byte]) {
                targets.push_back(state.next);
            }
        }
        const std::size_t clears = clears_;
        const StateId next = add(closure(targets, false, false));
        // 途中で状態を捨てたら、nowはもう使えない。
        if (clears == clears_) {
            transitions_[now * 256 + byte] = next;
        }
        return next;
    }
```

集まりから番号を引くのには、`std::map`を使います。同じ集まりには、必ず同じ番号を付けなければなりません。`closure`が最後に番号の順に並べ替えるのは、`{1、3}`と`{3、1}`を別のものとして数えないためです。

### 先頭と末尾

`^`は、テキストの先頭でだけ通れます。そこで、最初の状態を作るときだけ、`^`を通ります。それ以降は通りません。

`$`は難問です。状態を作るときには、次の文字で終わりかどうかが分かりません。そこで、`$`の状態を集まりに**残しておき**、「もしここでテキストが終われば、一致するか」を先に調べて、`is_match_at_end`に入れます。

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    // 何も読まずに行ける状態をすべて集め、番号の順に並べる。
    StateSet closure(const StateSet& from, bool at_begin, bool at_end) {
        std::ranges::fill(seen_, false);
        StateSet stack = from;
        StateSet result;
        while (!stack.empty()) {
            const StateId id = stack.back();
            stack.pop_back();
            if (seen_[id]) {
                continue;
            }
            seen_[id] = true;
            const State& state = nfa_.states[id];
            if (state.step == Step::split) {
                stack.push_back(state.next);
                stack.push_back(state.other);
            } else if (state.step == Step::begin) {
                if (at_begin) {
                    stack.push_back(state.next);
                }
            } else {
                // 「$」は、テキストが終わるまで集まりに残しておく。
                result.push_back(id);
                if (state.step == Step::end && at_end) {
                    stack.push_back(state.next);
                }
            }
        }
        std::ranges::sort(result);
        return result;
    }
```

## 30.5 メモリーに上限を付ける

状態1つにつき、256種類のバイトそれぞれの行き先を持つので、1 KiBを使います。30.2節のパターンを利用者に書かれると、いくらでも増えます。

覚えた状態が上限に達したら、**すべて捨てて、作り直します**。

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    // 集まりの番号を返す。初めてなら、番号を付けて覚える。
    StateId add(const StateSet& set) {
        if (const auto found = ids_.find(set); found != ids_.end()) {
            return found->second;
        }
        if (sets_.size() == max_states_) {
            clear();
        }
        const auto id = static_cast<StateId>(sets_.size());
        ids_.emplace(set, id);
        sets_.push_back(set);
        transitions_.resize(transitions_.size() + 256, unknown);
        infos_.push_back({contains_match(set),
                          contains_match(closure(set, false, true)), set.empty()});
        return id;
    }
```

<!-- file: include/stralgo/regex_dfa.hpp -->
```cpp
    // 最初の状態だけを残して、すべて捨てる。
    void clear() {
        const StateSet first = sets_[0];
        ids_.clear();
        sets_.clear();
        infos_.clear();
        transitions_.clear();
        ++clears_;
        add(first);
    }
```

捨てても、答えは変わりません。覚えていた内容は、NFAからいつでも計算し直せるからです。

注意するのは、**捨てた後に、古い番号を使わない**ことです。`make_transition`では、`add`の前後で捨てた回数を比べ、変わっていれば書き込みをやめます。捨てた後の`now`は、もう別の状態の番号かもしれません。

古い順に1つずつ捨てる方法もあります。その場合は、捨てた状態を指しているすべての場所を直す必要があります。まとめて捨てるほうが、ずっと簡単です。

## 30.6 テストする

前章のテストで、上限のないDFAと、**上限が2個**のDFAの両方を、正解役と比べています。上限が小さいと、ほとんど1文字ごとに捨てることになり、間違いが現れやすくなります。

`tests/regex_match_test.cpp`

<!-- file: tests/regex_match_test.cpp -->
```cpp
// 同じ状態の集まりを、別のものとして重ねて作らない。
TEST(RegexMatch, DfaMergesEqualSets) {
    std::mt19937 engine(20261229);
    regex::DfaMatcher matcher(parse("(a*b|b*a)+c$"));
    EXPECT_FALSE(matcher.is_match(random_text(engine, 5000, "ab")));
    EXPECT_EQ(matcher.state_count(), 2u);
}
```

<!-- file: tests/regex_match_test.cpp -->
```cpp
// 状態の数は指数的に増えうるが、上限を超えない。
TEST(RegexMatch, DfaKeepsStateLimit) {
    std::mt19937 engine(20261229);
    const Node node = parse("a" + repeated("[ab]", 12) + "c");
    const std::string text = random_text(engine, 20000, "ab");
    regex::DfaMatcher unlimited(node, 100000);
    regex::DfaMatcher limited(node, 100);
    EXPECT_FALSE(unlimited.is_match(text));
    EXPECT_GT(unlimited.state_count(), 4000u);
    EXPECT_FALSE(limited.is_match(text));
    EXPECT_LE(limited.state_count(), 100u);
    EXPECT_GT(limited.clear_count(), 0u);
    EXPECT_TRUE(limited.is_match(text + "c"));
}
```

1つ目は、**答えは正しいが、無駄がある**という間違いのためのテストです。並べ替えをやめると、答えは正しいまま、状態が余分に作られます。最初はこれを見つけるテストがなかったので、加えました。

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 気づいたテスト |
|---|---|
| 途中でも`^`を通る | `AllEnginesAgree` |
| 途中の位置から始めない | 3つのテスト |
| テキストの終わりで`$`を調べない | `AllEnginesAgree` |
| 捨てた後に、古い番号で書き込む | `AllEnginesAgree` |
| 集まりを並べ替えない | `DfaMergesEqualSets`だけ |
| 上限を守らない | `DfaKeepsStateLimit`だけ |
| 空のテキストで`$`を通らない | `AllEnginesAgree` |

## 30.7 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[30-lazy-dfa.json](../bench/results/30-lazy-dfa.json)にあります。

### 普通の検索

前章と同じ、1 MiBの英文と4つのパターンを、一緒に測り直しました。単位はミリ秒です。

<!-- bench: 30-lazy-dfa.json ms regex_scan/{c}/{r} literal,choice,class,digits nfa,dfa,std -->
| パターン | NFA | DFA | std::regex |
|---|---|---|---|
| `midnight` | 10.6（1.3%） | 1.68（2.6%） | 0.0855（3.0%） |
| 曜日3つ | 20.3（1.9%） | 1.66（0.8%） | 0.291（1.2%） |
| `[A-Z][a-z]+ing#` | 11.3（1.4%） | 1.69（1.5%） | 2.58（3.6%） |
| `\d\d\d-\d\d\d\d` | 10.2（1.1%） | 1.66（1.1%） | 1.66（0.7%） |

**事実。**

- DFAは、NFAの約6倍から約12倍速かった
- DFAの時間は、パターンが変わっても、ほとんど同じだった。どれも、1文字につき表を1回引くだけだからである
- `std::regex`との比較は、パターンによって分かれた。文字だけのパターンでは、`std::regex`が約20倍速い

文字だけのパターンなら、DFAより、専用の検索のほうが速くなります。この事実は、第33章と第34章で使います。

### 爆発する入力

前章の`^(a|aa)*b`です。単位はマイクロ秒です。

<!-- bench: 30-lazy-dfa.json us regex_explode/{c}/{r} 20,1000 nfa,dfa -->
| aの数 | NFA | DFA |
|---|---|---|
| 20 | 0.995（0.9%） | 0.0246（3.7%） |
| 1,000 | 28.5（2.3%） | 1.59（0.7%） |

DFAは、前の回に覚えた状態を使い続けるので、最初の1回より速い値です。

### 状態が増えるパターン

30.2節の`a[ab]…[ab]c`を、`a`と`b`だけの1 MiBから探します。DFAは、1回ごとに空の状態から作り直しました。単位はミリ秒です。

<!-- bench: 30-lazy-dfa.json ms regex_limit/{r} 4/1000,8/1000,12/10000,12/1000 x,x@states,x@clears -->
| kと、状態の上限 | 時間 | 最後に残った状態 | 捨てた回数 |
|---|---|---|---|
| k = 4、上限1,000 | 1.72（2.0%） | 32.0 | 0 |
| k = 8、上限1,000 | 4.80（3.0%） | 512 | 0 |
| k = 12、上限10,000 | 32.5（3.5%） | 8,190 | 0 |
| k = 12、上限1,000 | 949（0.8%） | 882 | 984 |

**事実。**

- 状態の数は、`2^(k+1)`になった
- 上限に収まらない場合は、収まる場合より約29倍遅くなった。約1,000回も捨てて、作り直したからである

最後の場合は、約0.9秒かかりました。NFAのまま進めるほうが速かったかもしれません（このパターンのNFAは未計測）。捨てる回数が多すぎたら、NFAに切り替えるという工夫も考えられます。どちらにしても、**答えは正しく、メモリーは上限を超えず、必ず終わります**。

## 30.8 いつ使うのか

使うとよいのは、次のような場面です。

- 1つのパターンで、大量のテキストを調べる
- 文字の種類の指定や、選択が多いパターン

向かないのは、次のような場面です。

- 一致した**範囲**が必要。この章のDFAは、始まりの位置を捨てている。まずDFAで有無を調べ、一致したテキストだけをNFAで調べ直すとよい
- テキストが短い。状態を作る手間を取り戻せない
- 多数のスレッドで1つを共有する。検索しながら表を書き換えるので、`is_match`は`const`ではない。スレッドごとに持つ

## まとめ

- NFAの状態の集まりに番号を付けると、1文字を表引き1回で進められる
- 状態は指数的に増えうるので、通ったものだけを作る
- 上限に達したら、すべて捨てて作り直す。答えは変わらない
- 普通のパターンでは、NFAの約6倍から約12倍速かった

これで、第6部は終わりです。第7部では、これまで「バイトの列」として扱ってきたテキストを、**文字**として正しく扱います。

## 練習問題

1. **（手で追う）** `a[ab]b`のDFAを、30.1節と同じ表にしてください。文字は、`a`、`b`、ほかの3種類とします。
2. **（考える）** `make_transition`の、捨てた回数の確認を消すと、何が起きますか。
3. **（コードを変える）** `[a-z]+[0-9]`では、`a`と`b`のどちらを読んでも、いつも同じ状態へ進みます。このような「同じ扱いになるバイト」をまとめると、表を小さくできます。パターンから、まとめた後の種類の数を求める関数を書いてください。
4. **（計測して考える）** 練習問題3のまとめ方を使うと、`transitions_`の大きさと、検索の時間は、それぞれどう変わるでしょうか。

解答例は[巻末](answers.md#第30章-dfaの遅延構築)にあります。

## 参考文献

1. M. O. Rabin, D. Scott. "Finite Automata and Their Decision Problems". *IBM Journal of Research and Development*, 3(2):114–125, 1959. <https://doi.org/10.1147/rd.32.0114>
