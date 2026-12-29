# 第29章 Thompson NFA

前章で、パターンを構文木に変えました。いよいよ、テキストから探します。

まず、最も素直な方法を作ります。選択肢を1つ試し、うまくいかなければ戻って、別の選択肢を試します。短いコードで、正しく動きます。ところが、`a`を25個並べただけのテキストに`^(a|aa)*b`を試すと、約180万回も調べることになります。

この章では、行き詰まる理由を調べ、**すべての可能性を同時に進める**方法で解決します。

章を終えると、次のことができるようになります。

- バックトラックによる検索を作り、手間が爆発する入力を作れる
- 構文木から、NFAという図を作れる
- 状態の集まりを同時に進めて、手間の上限を保証できる

## 29.1 試して、戻る

`ab*c`を、`abbc`の先頭から試します。

1. `a`を読む
2. `b*`で、`b`を読めるだけ読む（2回）
3. `c`を読む。一致した

`b*`の後に`c`がなければ、`b`を1回だけ読んだことにして、やり直します。それでもだめなら、0回にします。このように、行き止まりから直前の分かれ道へ戻る方法を、**バックトラック**と呼びます。

コードでは、「**残りの部分が一致するか**」を調べる関数`rest`を渡していきます。自分が一致したら`rest`を呼び、`false`が返ってきたら、別の選択肢を試します。

`include/stralgo/regex_backtrack.hpp`

<!-- file: include/stralgo/regex_backtrack.hpp -->
```cpp
    // 続きを調べる関数。残りも一致すれば、trueを返す。
    using Rest = std::function<bool(std::size_t)>;
```

<!-- file: include/stralgo/regex_backtrack.hpp -->
```cpp
    static bool match(const Node& node, std::string_view text, std::size_t at,
                      std::uint64_t& steps, const Rest& rest) {
        ++steps;
        switch (node.kind) {
            case Kind::empty:
                return rest(at);
            case Kind::bytes:
                return at < text.size() && node.set[to_index(text[at])] && rest(at + 1);
            case Kind::begin:
                return at == 0 && rest(at);
            case Kind::end:
                return at == text.size() && rest(at);
            case Kind::concat:
                return match_from(node, 0, text, at, steps, rest);
            case Kind::alternate:
                return std::ranges::any_of(node.children, [&](const Node& child) {
                    return match(child, text, at, steps, rest);
                });
            case Kind::star:
                return repeat(node.children[0], text, at, steps, rest) || rest(at);
            case Kind::plus:
                return match(node.children[0], text, at, steps, [&](std::size_t next) {
                    return repeat(node.children[0], text, next, steps, rest) ||
                           rest(next);
                });
            case Kind::optional:
                return match(node.children[0], text, at, steps, rest) || rest(at);
        }
        std::unreachable();
    }
```

`std::function<bool(std::size_t)>`は、位置を受け取って`bool`を返すものなら、関数でもラムダ式でも入れられる型です。`std::unreachable`はC++23の関数で、「ここには来ない」ことをコンパイラーに伝えます。すべての種類を`switch`で扱っているので、最後の行に来ることはありません。

`concat`と繰り返しは、次の関数が受け持ちます。

<!-- file: include/stralgo/regex_backtrack.hpp -->
```cpp
    // index番目以降の子に、順に一致するかを調べる。
    static bool match_from(const Node& node, std::size_t index, std::string_view text,
                           std::size_t at, std::uint64_t& steps, const Rest& rest) {
        if (index == node.children.size()) {
            return rest(at);
        }
        return match(node.children[index], text, at, steps, [&](std::size_t next) {
            return match_from(node, index + 1, text, next, steps, rest);
        });
    }
```

<!-- file: include/stralgo/regex_backtrack.hpp -->
```cpp
    // 1回以上繰り返す。進まなかった繰り返しは、終わらなくなるので数えない。
    static bool repeat(const Node& child, std::string_view text, std::size_t at,
                       std::uint64_t& steps, const Rest& rest) {
        return match(child, text, at, steps, [&](std::size_t next) {
            return next != at && (repeat(child, text, next, steps, rest) || rest(next));
        });
    }
```

`next != at`は、**何も読まずに繰り返す**ことを防ぎます。`(a*)*`では、内側の`a*`が空文字列にも一致するので、この確認がないと、同じ場所で永久に繰り返します。

## 29.2 25文字で行き詰まる

`^(a|aa)*b`を、`a`だけが並んだテキストに試します。`b`がないので、一致しません。

しかし、一致しないと言い切るには、**すべての方法を試す**必要があります。`(a|aa)*`は、`a`の並びを、1個ずつと2個ずつに区切ります。4個なら、次の5通りがあります。

```
a a a a    aa a a    a aa a    a a aa    aa aa
```

`n`個を区切る方法は、フィボナッチ数になります。25個なら121,393通りです。`a`が1個増えるたびに、約1.6倍になります。

調べた回数と時間を計測しました。時間の単位はマイクロ秒です。

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[29-thompson-nfa.json](../bench/results/29-thompson-nfa.json)にあります。

<!-- bench: 29-thompson-nfa.json us regex_explode/{c}/{r} 5,10,15,20,25 backtrack@steps,backtrack -->
| aの数 | 調べた回数 | 時間 |
|---|---|---|
| 5 | 125 | 0.651（1.6%） |
| 10 | 1,330 | 7.29（2.6%） |
| 15 | 14,500 | 80.5（0.8%） |
| 20 | 161,000 | 900（3.8%） |
| 25 | 1,790,000 | 9,860（1.4%） |

**事実。** `a`が5個増えるたびに、約11倍になりました。1.6の5乗は約10.5なので、理屈と合います。25個で約10ミリ秒です。このまま増えると、50個では約11の5乗倍、つまり約16万倍の、約26分になる計算です（未計測）。

MSVCの`std::regex`も、同じ入力で苦しみます。

`tests/regex_match_test.cpp`

<!-- file: tests/regex_match_test.cpp -->
```cpp
// MSVCのstd::regexは、手間が増えすぎると、答えを出さずに例外を投げる。
TEST(RegexMatch, StdRegexGivesUp) {
    const auto gives_up = [](const char* pattern, std::size_t size) {
        try {
            EXPECT_FALSE(
                std::regex_search(std::string(size, 'a'), std::regex(pattern)));
            return false;
        } catch (const std::regex_error& error) {
            return error.code() == std::regex_constants::error_complexity;
        }
    };
    EXPECT_FALSE(gives_up("^(a|aa)*b", 20));
    EXPECT_TRUE(gives_up("^(a|aa)*b", 25));
    EXPECT_FALSE(gives_up("(a|b)*c", 100));
    EXPECT_TRUE(gives_up("(a|b)*c", 1000));
}
```

20個までは答えを出しましたが、25個では、答えの代わりに`error_complexity`という**例外**を投げました。`(a|b)*c`のような普通のパターンでも、1,000文字の`a`で例外になりました。時間がかかりすぎないように、手間に上限を設けているのです。止まらないよりはよいのですが、答えは分かりません。

このような入力を、サービスに送り付ける攻撃もあります。**ReDoS**（正規表現によるサービス妨害）と呼ばれます。

## 29.3 同じことを何度も調べている

無駄はどこにあるのでしょうか。`aa a a`と区切っても、`a aa a`と区切っても、4文字読んだ後にすることは**まったく同じ**です。「`a`、`aa`、`b`のどれかを読む」だけです。それなのに、バックトラックは、そこまでの道が違うたびに、続きを調べ直します。

大事なのは、**どの道で来たか**ではなく、**いま、パターンのどこにいるか**です。

パターンの中の「いる場所」は、数が限られています。1文字読むたびに、「いまいる可能性のある場所」を**すべて**求めれば、調べ直しはなくなります。

これは、第10章のShift-Or法と同じ考えです。あのときは、場所が一列に並んでいたので、ビット列で表せました。正規表現では、場所が枝分かれするので、図で表します。

## 29.4 NFAを作る

場所を**状態**、進み方を矢印で表します。`ab*c`は、次のようになります。

```mermaid
graph LR
    4(("4")) -- a --> 2(("2<br>分かれ道"))
    2 --> 3(("3"))
    3 -- b --> 2
    2 --> 1(("1"))
    1 -- c --> 0(("0<br>一致"))
```

状態2からは、**何も読まずに**、状態3と状態1の両方へ進めます。第15章のAho-Corasick法のオートマトンは、1文字で進む先が必ず1つに決まりました。このように、進む先が複数あってよいものを、**非決定性有限オートマトン（NFA）**と呼びます。

表にすると、次のとおりです。

| 状態 | 種類 | next | other |
|---|---|---|---|
| 0 | 一致 |  |  |
| 1 | `c`を読む | 0 |  |
| 2 | 分かれ道 | 3 | 1 |
| 3 | `b`を読む | 2 |  |
| 4 | `a`を読む | 2 |  |

`include/stralgo/regex_nfa.hpp`

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
enum class Step {
    bytes,  // 集合に含まれる1バイトを読んで、nextへ進む。
    split,  // 何も読まずに、nextとotherの両方へ進む。
    begin,  // テキストの先頭なら、何も読まずにnextへ進む。
    end,    // テキストの末尾なら、何も読まずにnextへ進む。
    match,  // 一致した。
};
```

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
struct State {
    Step step;
    StateId next = 0;
    StateId other = 0;
    ByteSet set;
};
```

構文木からの変換は、Thompsonが1968年の論文で示した考え方です［1］。部品ごとに、「一致した後の行き先」`next`を受け取り、自分の入口を返します。だから、**後ろの部品から**作ります。

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
    // nodeに一致した後でnextへ進む部品を作り、その入口を返す。
    StateId compile(const Node& node, StateId next) {
        switch (node.kind) {
            case Kind::empty:
                return next;
            case Kind::bytes:
                return add({Step::bytes, next, 0, node.set});
            case Kind::begin:
                return add({Step::begin, next});
            case Kind::end:
                return add({Step::end, next});
            case Kind::concat:
                for (std::size_t i = node.children.size(); i-- > 0;) {
                    next = compile(node.children[i], next);
                }
                return next;
            case Kind::alternate: {
                StateId entry = compile(node.children.back(), next);
                for (std::size_t i = node.children.size() - 1; i-- > 0;) {
                    entry = add({Step::split, compile(node.children[i], next), entry});
                }
                return entry;
            }
            case Kind::star:
                return loop(node, next).second;
            case Kind::plus:
                return loop(node, next).first;
            case Kind::optional:
                return add({Step::split, compile(node.children[0], next), next});
        }
        std::unreachable();
    }
```

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
    // 繰り返しの輪を作り、中身の入口と、分かれ道の番号を返す。
    std::pair<StateId, StateId> loop(const Node& node, StateId next) {
        const StateId split = add({Step::split, 0, next});
        const StateId body = compile(node.children[0], split);
        nfa_.states[split].next = body;
        return {body, split};
    }
```

繰り返しでは、中身を作るために分かれ道の番号が必要で、分かれ道を作るために中身の番号が必要です。そこで、分かれ道を先に作り、中身の番号を後から書き込みます。

`a*`と`a+`の違いは、**入口だけ**です。`a*`は分かれ道から入り、`a+`は中身から入ります。

状態の数は、構文木のノードの数と、ほぼ同じです。

## 29.5 すべての状態を同時に進める

`xabbc`から`ab*c`を探します。分かれ道は、行き先の状態に置き換えて書きます。

| 読んだ文字数 | 読んだ文字 | いまいる状態 |  |
|---|---|---|---|
| 0 | （開始） | 4 |  |
| 1 | `x` | 4 |  |
| 2 | `a` | 1、3、4 |  |
| 3 | `b` | 1、3、4 |  |
| 4 | `b` | 1、3、4 |  |
| 5 | `c` | 0、4 | 一致 |

どの位置からも一致が始まるかもしれないので、入口の状態4を、毎回加えています。最後の文字を読んだとき、状態0が入りました。`ab*c`に一致する部分が、ここで終わります。

コードの中心は、「何も読まずに行ける状態を、すべて加える」関数です。

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
    // 何も読まずに行ける状態を、すべて加える。先に加えたもの（より左）を残す。
    void follow(StateId id, std::size_t start, std::size_t at, std::string_view text,
                Threads& threads, std::vector<StateId>& stack) const {
        stack.push_back(id);
        while (!stack.empty()) {
            const StateId top = stack.back();
            stack.pop_back();
            if (threads.visited[top] == at) {
                continue;
            }
            threads.visited[top] = at;
            const State& state = nfa_.states[top];
            if (state.step == Step::split) {
                stack.push_back(state.other);
                stack.push_back(state.next);
            } else if (state.step == Step::begin || state.step == Step::end) {
                if (at == (state.step == Step::begin ? 0 : text.size())) {
                    stack.push_back(state.next);
                }
            } else {
                threads.states.push_back(top);
                threads.starts[top] = start;
            }
        }
    }
```

`visited[top] == at`なら、この位置で一度加えています。**同じ状態を2回加えない**ことが、この方法の要です。集まりの大きさは、必ず状態の数以下になります。`(a*)*`のように、何も読まずに一周できる輪があっても、ここで止まります。

**手間。** テキストの長さを`n`、状態の数を`m`とすると、1文字につき最大`m`個の状態を調べるので、最悪の場合でも`O(nm)`です。どんなパターンでも、この上限を超えません。

## 29.6 一致した範囲を求める

どこに一致したかも知りたいときは、状態ごとに**始まりの位置**を一緒に運びます。

同じ状態に、違う位置から始まった2つの道が着くことがあります。この先は同じなので、片方だけを残します。残すのは、**より左から始まった**ほうです。

この本では、「最も左から始まり、その中で最も長い」一致を返すことにします。

<!-- file: include/stralgo/regex_nfa.hpp -->
```cpp
    // 一致を見つけるたびにkeep_goingを呼び、falseなら終わる。
    template <class KeepGoing>
    std::optional<Match> run(std::string_view text, KeepGoing keep_going) const {
        Threads now{{},
                    std::vector<std::size_t>(nfa_.states.size()),
                    std::vector<std::size_t>(nfa_.states.size(), never)};
        Threads next = now;
        std::vector<StateId> stack;
        std::optional<Match> best;
        for (std::size_t at = 0;; ++at) {
            // まだ一致がなければ、この位置からも始める。
            if (!best) {
                follow(nfa_.start, at, at, text, now, stack);
            }
            next.states.clear();
            for (const StateId id : now.states) {
                const State& state = nfa_.states[id];
                const std::size_t start = now.starts[id];
                if (best && start > best->begin) {
                    continue;  // もっと左から始まる一致がある。
                }
                if (state.step == Step::match) {
                    best = Match{start, at};
                    if (!keep_going(*best)) {
                        return best;
                    }
                } else if (at < text.size() && state.set[to_index(text[at])]) {
                    follow(state.next, start, at + 1, text, next, stack);
                }
            }
            std::swap(now, next);
            if (at == text.size() || (best && now.states.empty())) {
                return best;
            }
        }
    }
```

一致を見つけても、すぐには終わりません。同じ位置から始まる、もっと長い一致があるかもしれないからです。いまいる状態がなくなったら終わります。一致の有無だけなら、最初の1つで止まれます。

状態を並べる順序にも意味があります。前から残っている状態は、すべて、いまの位置より左から始まっています。そこで、入口の状態は**最後に**加えます。先に入った状態は上書きされないので、より左の始まりが残ります。

なお、多くの正規表現ライブラリは、「最も長い」ではなく、「先に書いた選択肢を優先する」という決まりです。`a|ab`を`ab`から探すと、この本の方法は`ab`を、`std::regex`の標準の設定は`a`を返します。

## 29.7 テストする

正解役には、定義をそのまま書いた関数を使います。「ある位置から始めて、終われる位置の**集合**」を、構文木に沿って求めます。遅くて構いません。

<!-- file: tests/regex_match_test.cpp -->
```cpp
// 正解役。atから始めて一致できる、すべての終わりの位置を、定義のとおりに求める。
std::set<std::size_t> ends(const Node& node, std::string_view text, std::size_t at) {
    std::set<std::size_t> result;
    switch (node.kind) {
        case Kind::empty:
            return {at};
        case Kind::bytes:
            if (at < text.size() && node.set[to_index(text[at])]) {
                result.insert(at + 1);
            }
            return result;
        case Kind::begin:
            return at == 0 ? std::set{at} : result;
        case Kind::end:
            return at == text.size() ? std::set{at} : result;
        case Kind::concat:
            result = {at};
            for (const Node& child : node.children) {
                std::set<std::size_t> next;
                for (const std::size_t middle : result) {
                    next.merge(ends(child, text, middle));
                }
                result = next;
            }
            return result;
        case Kind::alternate:
            for (const Node& child : node.children) {
                result.merge(ends(child, text, at));
            }
            return result;
        case Kind::optional:
            result = ends(node.children[0], text, at);
            result.insert(at);
            return result;
        case Kind::star:
        case Kind::plus: {
            if (node.kind == Kind::star) {
                result.insert(at);
            }
            // 新しい位置が増えなくなるまで、もう1回ずつ繰り返す。
            std::set<std::size_t> from{at};
            while (!from.empty()) {
                std::set<std::size_t> added;
                for (const std::size_t position : from) {
                    for (const std::size_t next :
                         ends(node.children[0], text, position)) {
                        if (result.insert(next).second) {
                            added.insert(next);
                        }
                    }
                }
                from = added;
            }
            return result;
        }
    }
    return result;
}
```

パターンも、文法に合うように、ランダムに作ります。3,000個のパターンと、それぞれ5個のテキストで、バックトラック、NFA、次章のDFAがすべて一致することを確かめました。`std::regex`とも、一致の有無を比べています。同じ人が書いた正解役と本体が、同じ勘違いをしているかもしれないからです。

コードを8通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| バックトラックで、空の繰り返しを許す | ASanがスタックのあふれを報告した |
| `a+`を`a*`と同じにする | 見つけた |
| `a?`を必須にする | 見つけた |
| 右から始まる一致で、左の一致を上書きする | 見つけた |
| 途中の位置から始めない | 見つけた |
| 同じ状態を何度も加える | 失敗し、時間内に終わらなかった |
| `$`を`^`と同じにする | 見つけた |
| 連結を、前の部品から作る | 見つけた |

## 29.8 計測する

### 爆発する入力

同じ`^(a|aa)*b`です。単位はマイクロ秒です。

<!-- bench: 29-thompson-nfa.json us regex_explode/{c}/{r} 5,10,15,20 backtrack,std,nfa -->
| aの数 | バックトラック | std::regex | NFA |
|---|---|---|---|
| 5 | 0.651（1.6%） | 0.690（1.5%） | 0.521（4.5%） |
| 10 | 7.29（2.6%） | 7.89（2.0%） | 0.672（1.3%） |
| 15 | 80.5（0.8%） | 86.8（1.0%） | 0.820（2.8%） |
| 20 | 900（3.8%） | 972（3.3%） | 0.959（4.8%） |

<!-- bench: 29-thompson-nfa.json us regex_explode/{c}/{r} 25,1000 nfa -->
| aの数 | NFA |
|---|---|
| 25 | 1.10（2.4%） |
| 1,000 | 28.6（0.8%） |

**事実。** NFAは、25文字で約1マイクロ秒、1,000文字でも約30マイクロ秒でした。バックトラックが約10ミリ秒かかった25文字では、約9,000倍の差があります。

### 普通の検索

どれも1 MiBの英文には一致しないパターンです。「曜日3つ」は`Sunday|Monday|Friday`です。単位はミリ秒です。

<!-- bench: 29-thompson-nfa.json ms regex_scan/{c}/{r} literal,choice,class,digits backtrack,nfa,std -->
| パターン | バックトラック | NFA | std::regex |
|---|---|---|---|
| `midnight` | 9.59（1.1%） | 10.7（1.1%） | 0.0852（3.1%） |
| 曜日3つ | 27.2（0.7%） | 20.6（5.4%） | 0.293（1.9%） |
| `[A-Z][a-z]+ing#` | 10.5（3.1%） | 11.3（1.7%） | 2.59（1.3%） |
| `\d\d\d-\d\d\d\d` | 9.33（1.0%） | 10.2（1.0%） | 1.66（0.9%） |

**事実。**

- バックトラックとNFAの差は、どれも2倍未満だった
- `std::regex`は、この章の2つの方法より、約4倍から120倍以上速かった

普通のパターンでは、NFAを使っても速くはなりません。1文字ごとに、状態の一覧を作り直すからです。

`std::regex`が、文字だけの`midnight`で特に速かったのは、パターンの先頭の文字を、まとめて探しているからだと考えられます（推測。内部は計測していません）。複雑なパターンでは差が縮まり、前の節のような入力では例外になります。

## 29.9 いつ使うのか

**バックトラック**が向くのは、次のような場面です。

- パターンもテキストも、自分で決めたもので、短い
- `(a+)\1`のような、**前に一致した内容**を使う記法が必要。NFAは「いまの場所」しか覚えないので、扱えない

**NFA**が向くのは、次のような場面です。

- パターンかテキストを、利用者が決める。最悪の場合の時間を保証したい
- 一致した範囲も知りたい

`std::regex`を使うなら、テキストの長さに気を付け、`std::regex_error`を必ず捕まえます。外から来たパターンを扱う本番のプログラムには、最悪の場合の時間を保証するライブラリを選びます。たとえばGoogleのRE2は、時間がテキストの長さに比例することを、設計の目標として掲げています［2］。この章と同じ問題を扱った読み物には、Coxの記事があります［3］。

## まとめ

- バックトラックは、同じ場所からの続きを何度も調べ直すので、手間が爆発しうる
- 「どの道で来たか」ではなく「いまどこにいるか」だけを覚えれば、手間は`O(nm)`に収まる
- 構文木を後ろから変換すると、NFAができる
- 普通のパターンでは、NFAは速くない

次の第30章では、NFAの「状態の集まり」に番号を付けて覚え、1文字を表引き1回で進めます。

## 練習問題

1. **（手で追う）** `(a|b)a+`のNFAを、29.4節と同じ表にしてください。
2. **（手で追う）** そのNFAで`bcaa`を調べ、29.5節と同じ表を書いてください。
3. **（コードを変える）** `find`を使って、重ならない一致を、左から順にすべて返す関数を書いてください。`a*`のように、空文字列に一致するパターンで、止まらなくならないように気を付けてください。
4. **（計測して考える）** 状態の数を増やすと、NFAの時間はどう変わるでしょうか。`Sunday|Monday|Friday`の曜日を、2つと7つにして測ってください。

解答例は[巻末](answers.md#第29章-thompson-nfa)にあります。

## 参考文献

1. Ken Thompson. "Programming Techniques: Regular expression search algorithm". *Communications of the ACM*, 11(6):419–422, 1968. <https://doi.org/10.1145/363347.363387>
2. Google. "RE2, a regular expression library"（README）. <https://github.com/google/re2>
3. Russ Cox. "Regular Expression Matching Can Be Simple And Fast". 2007. <https://swtch.com/~rsc/regexp/regexp1.html>
