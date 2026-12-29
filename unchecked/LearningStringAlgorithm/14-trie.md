# 第14章 トライ

第2部では、1つのパターンを探しました。ここからは、**たくさんの語**を一度に扱います。

辞書に、`car`、`card`、`care`、`cat`、`dog`の5語があるとします。次の3つに、どう答えればよいでしょうか。

1. `card`は辞書にあるか
2. `car`で始まる語は、どれとどれか
3. `cardinal`という文字列の先頭から取れる、最も長い語はどれか

1つ目だけなら、標準の`std::unordered_map`で十分です。しかし、ハッシュ表は、語を丸ごと比べることしかできません。`car`と`card`が似ていることを知らないので、2つ目には答えられません。

この章で作る**トライ（trie）**は、共通する先頭の部分をまとめて持つ木です。1960年に、Fredkinが論文「Trie memory」を発表しています［1］。3つの質問に、どれも先頭から1文字ずつたどって答えます。

章を終えると、次のことができるようになります。

- 接頭辞を共有する木を作り、検索できる
- 子の持ち方によって、速さとメモリーがどう変わるかを説明できる
- ハッシュ表や、並べ替えた配列で足りる場面を見分けられる

## 14.1 先頭の部分を共有する

文字列の先頭の部分を、**接頭辞（prefix）**と呼びます。`car`は、`card`と`care`の接頭辞です。

5つの語を、先頭から1文字ずつ木に入れます。同じ接頭辞は、1回だけ書きます。

```
（根）
├─ c
│  └─ a
│     ├─ r ●car
│     │  ├─ d ●card
│     │  └─ e ●care
│     └─ t ●cat
└─ d
   └─ o
      └─ g ●dog
```

木の1つ1つの点を**ノード**、一番上のノードを**根**と呼びます。根からあるノードまでの文字をつなげると、1つの接頭辞になります。●は、そこで語が終わる印です。

●が必要なのは、`car`のように、語の途中にも語があるからです。`ca`まではたどれますが、●がないので、辞書の語ではありません。

5語の文字は、全部で17文字です。木のノードは、根を入れて10個です。`car`の3文字を3つの語で共有したので、その分だけ少なくなりました。

`card`を加える様子を追います。`cat`と`car`が、すでに入っているとします。

| 読む文字 | 子があるか | すること |
|---|---|---|
| `c` | ある | 進む |
| `a` | ある | 進む |
| `r` | ある | 進む |
| `d` | ない | ノードを作って進む |
| （終わり） | | 印を付ける |

検索も同じ道をたどります。途中で子がなくなれば、その語はありません。

## 14.2 子をどう持つか

ノードは、「次の文字」から「子のノード」を引く表を持ちます。この表の作り方で、トライの性質が決まります。この章では2つ作って比べます。

### 256個の欄を用意する

`include/stralgo/trie.hpp`

<!-- file: include/stralgo/trie.hpp -->
```cpp
// ノードの番号。0は根で、だれの子にもならないので、「子がない」の印にも使う。
using NodeId = std::uint32_t;
```

<!-- file: include/stralgo/trie.hpp -->
```cpp
// 256個の欄を持ち、文字を添字にして子を引く。
class ArrayChildren {
public:
    NodeId find(char c) const {
        return next_[to_index(c)];
    }

    void add(char c, NodeId child) {
        next_[to_index(c)] = child;
    }

    // 子を、文字の小さい順に渡す。
    template <class Visit>
    void for_each(Visit visit) const {
        for (const NodeId child : next_) {
            if (child != 0) {
                visit(child);
            }
        }
    }

    std::size_t extra_bytes() const {
        return 0;
    }

private:
    std::array<NodeId, 256> next_{};
};
```

文字を添字にすれば、1回で子が見つかります。`to_index`は、第4章で作った、`char`を0から255までの添字に変える関数です。

代わりに、子が1つしかなくても、256個の欄を持ちます。1つのノードで1 KiBです。

ノードは、ポインターではなく番号で指します。番号は4バイトで、64ビット環境のポインターの半分です。

### ある子だけを並べる

<!-- file: include/stralgo/trie.hpp -->
```cpp
// ある子だけを、文字の小さい順に並べて持つ。
class SortedChildren {
public:
    NodeId find(char c) const {
        const auto at = lower_bound(c);
        return at != edges_.end() && at->label == c ? at->child : 0;
    }

    // cの子が、まだないこと。
    void add(char c, NodeId child) {
        edges_.insert(lower_bound(c), Edge{c, child});
    }

    template <class Visit>
    void for_each(Visit visit) const {
        for (const Edge& edge : edges_) {
            visit(edge.child);
        }
    }

    std::size_t extra_bytes() const {
        return edges_.size() * sizeof(Edge);
    }

private:
    struct Edge {
        char label;
        NodeId child;
    };

    std::vector<Edge>::const_iterator lower_bound(char c) const {
        return std::ranges::lower_bound(
            edges_, to_index(c), {}, [](const Edge& e) { return to_index(e.label); });
    }

    std::vector<Edge> edges_;
};
```

必要な子だけを、文字の順に並べます。探すときは二分探索です。欄の無駄はなくなりますが、子を見つけるまでに何回か比べます。

`std::ranges::lower_bound`は、並んだ列から、指定した値以上の最初の位置を探す、C++20の関数です。最後の引数は、要素から比べる値を取り出す関数です。ここでも`to_index`を通します。`char`のまま比べると、0x80以上のバイトの順序が変わるからです。

## 14.3 木を作り、たどる

トライ本体は、子の持ち方を型の引数で受け取ります。どちらでも、同じコードが使えます。

<!-- file: include/stralgo/trie.hpp -->
```cpp
    // 語を加える。すでにあれば、何も変えずにfalseを返す。
    bool insert(std::string_view key, std::uint32_t value) {
        NodeId node = 0;
        for (const char c : key) {
            NodeId child = nodes_[node].children.find(c);
            if (child == 0) {
                child = static_cast<NodeId>(nodes_.size());
                nodes_.emplace_back();
                nodes_[node].children.add(c, child);
            }
            node = child;
        }
        if (nodes_[node].value) {
            return false;
        }
        nodes_[node].value = value;
        return true;
    }
```

語には、好きな番号を付けられるようにしました。`std::optional`は、「値がない」状態を持てる型です。値があることが、●の印を兼ねます。

`insert`には、間違えやすい場所があります。`nodes_`は`std::vector`なので、`emplace_back`で要素を増やすと、**中身が別の場所に移ることがあります**。次のように、参照を持ったまま増やすと、移った後の古い場所を書き換えてしまいます。

```cpp
// 間違い：emplace_backの後、parentは無効かもしれない。
Node& parent = nodes_[node];
nodes_.emplace_back();
parent.children.add(c, child);
```

番号で指していれば、増やした後に`nodes_[node]`と引き直すだけで済みます。

### 語を探す

<!-- file: include/stralgo/trie.hpp -->
```cpp
    // 語に付けた値を返す。
    std::optional<std::uint32_t> find(std::string_view key) const {
        const std::optional<NodeId> node = descend(key);
        return node ? nodes_[*node].value : std::nullopt;
    }
```

`descend`は、根から1文字ずつたどる関数です。

<!-- file: include/stralgo/trie.hpp -->
```cpp
    // 根からkeyの文字をたどる。途中で子がなくなれば、何も返さない。
    std::optional<NodeId> descend(std::string_view key) const {
        NodeId node = 0;
        for (const char c : key) {
            node = nodes_[node].children.find(c);
            if (node == 0) {
                return std::nullopt;
            }
        }
        return node;
    }
```

### 最も長い語を探す

<!-- file: include/stralgo/trie.hpp -->
```cpp
    // textの先頭にある語のうち、最も長いものを返す。
    std::optional<PrefixMatch> longest_prefix(std::string_view text) const {
        std::optional<PrefixMatch> best;
        NodeId node = 0;
        for (std::size_t length = 0;; ++length) {
            if (nodes_[node].value) {
                best = PrefixMatch{length, *nodes_[node].value};
            }
            if (length == text.size()) {
                return best;
            }
            node = nodes_[node].children.find(text[length]);
            if (node == 0) {
                return best;
            }
        }
    }
```

たどる途中で語が見つかるたびに、覚え直します。`cardinal`なら、3文字目で`car`、4文字目で`card`を覚え、5文字目の`i`で子がなくなって終わります。答えは`card`です。

これは、辞書を使って文を語に区切るときなどに使えます（練習問題2）。

### 接頭辞で始まる語を集める

<!-- file: include/stralgo/trie.hpp -->
```cpp
    // prefixで始まる語の値を、語の辞書順ですべて返す。
    std::vector<std::uint32_t> with_prefix(std::string_view prefix) const {
        std::vector<std::uint32_t> values;
        const std::optional<NodeId> start = descend(prefix);
        if (!start) {
            return values;
        }
        std::vector<NodeId> stack{*start};
        while (!stack.empty()) {
            const Node& node = nodes_[stack.back()];
            stack.pop_back();
            if (node.value) {
                values.push_back(*node.value);
            }
            // 小さい文字の子を先に取り出せるよう、逆順に積む。
            const auto pushed = static_cast<std::ptrdiff_t>(stack.size());
            node.children.for_each([&](NodeId child) { stack.push_back(child); });
            std::reverse(stack.begin() + pushed, stack.end());
        }
        return values;
    }
```

接頭辞までたどり、そこから下のノードをすべて訪ねます。子を文字の順に訪ねるので、結果は**辞書の順**に並びます。

関数が自分自身を呼ぶ形でも書けます。しかし、とても長い語があると、呼び出しが深くなりすぎて、スタックがあふれるおそれがあります。ここでは、これから訪ねるノードを自分で`stack`に積みました。

## 14.4 どのくらいかかるのか

語の長さを`m`とします。

| 操作 | 配列トライ | 整列トライ |
|---|---|---|
| 語を探す | O(m) | O(m log k) |
| ノード1つの大きさ | 約1 KiB | 32バイト＋子1つにつき8バイト |

`k`は、1つのノードの子の数で、最大256です。どちらも、**辞書の語の数`n`が出てきません**。並べ替えた配列の二分探索は、最悪でO(m log n)です。語が増えると、比べる回数も増えます。

これだけを見ると、トライが最も速そうです。本当にそうかは、14.6節で確かめます。

## 14.5 テストする

2つのトライに、同じテストを適用します。GoogleTestの**型付きテスト**を使うと、型だけを変えて、同じテストを繰り返せます。

`tests/trie_test.cpp`

<!-- file: tests/trie_test.cpp -->
```cpp
template <class T>
class TrieTest : public ::testing::Test {};

using TrieTypes = ::testing::Types<trie::ArrayTrie, trie::SortedTrie>;
TYPED_TEST_SUITE(TrieTest, TrieTypes);
```

<!-- file: tests/trie_test.cpp -->
```cpp
TYPED_TEST(TrieTest, SmallDictionary) {
    TypeParam dictionary;
    const std::vector<std::string> words{"cat", "car", "dog", "care", "card"};
    for (std::uint32_t i = 0; i < words.size(); ++i) {
        EXPECT_TRUE(dictionary.insert(words[i], i));
    }
    EXPECT_FALSE(dictionary.insert("cat", 99));
    EXPECT_EQ(dictionary.node_count(), 10u);

    EXPECT_EQ(dictionary.find("cat"), 0u);
    EXPECT_EQ(dictionary.find("ca"), std::nullopt);
    EXPECT_EQ(dictionary.find("cats"), std::nullopt);

    EXPECT_EQ(dictionary.longest_prefix("cardinal"), (PrefixMatch{4, 4}));
    EXPECT_EQ(dictionary.longest_prefix("carpet"), (PrefixMatch{3, 1}));
    EXPECT_EQ(dictionary.longest_prefix("cow"), std::nullopt);

    // car、card、careの順。
    EXPECT_EQ(dictionary.with_prefix("car"), (Values{1, 4, 3}));
    EXPECT_EQ(dictionary.with_prefix("x"), Values{});
}
```

`TypeParam`が、テストしている型になります。

大きなテストでは、`std::map`を正解役にしました。短いランダムな語を60個ずつ加え、すべての操作の結果を比べます。空の語、NUL、0x80以上のバイトも含めました。

コードを7通りに壊すと、すべて見つかりました。

| 壊し方 | 結果 |
|---|---|
| 整列トライで、`char`のまま順序を比べる | 見つけた。気づいたのは`std::map`との比較だけ |
| 子を積んだ後、逆順にしない | 見つけた |
| 同じ語を加えると、値を上書きする | 見つけた |
| 最長ではなく、最初に見つけた語を返す | 見つけた |
| 二分探索の後、文字が同じか確かめない | 見つけた |
| 子がないとき、根に戻って続ける | 見つけた |
| 参照を持ったまま、ノードを増やす | 見つけた |

## 14.6 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[14-trie.json](../bench/results/14-trie.json)にあります。

語は、2種類をプログラムで作りました。実際の辞書ではありません。

- **音節の語**：決まった40種類の音節を、2個から4個つなげる。接頭辞をよく共有する
- **ランダムな語**：`a`から`z`までを、ランダムに10個並べる。最初の数文字しか共有しない

比べる相手は、`std::unordered_map`（ハッシュ表）、`std::map`、並べ替えた配列の二分探索です。

### 大きさ

語1つあたりの平均です。時間ではなく、個数とバイト数です。

<!-- bench: 14-trie.json ns trie_size/{c}/{r} syllable/1000,syllable/10000,syllable/100000,random/10000 array@letters,array@nodes,array@bytes,sorted@bytes -->
| 語 | 文字数 | ノード数 | 配列トライ（バイト） | 整列トライ（バイト） |
|---|---|---|---|---|
| 音節の語、1,000語 | 7.41 | 4.27 | 4,410 | 171 |
| 音節の語、10,000語 | 8.04 | 3.31 | 3,420 | 132 |
| 音節の語、100,000語 | 8.77 | 2.60 | 2,680 | 104 |
| ランダムな語、10,000語 | 10.0 | 7.82 | 8,070 | 313 |

**事実。** 音節の語では、語が増えるほど、1語あたりのノードが減りました。前の語と接頭辞を共有できるからです。100,000語では、平均約8.8文字の語が、約2.6個のノードで済んでいます。

それでも、配列トライは1語に約2.6 KiBを使います。整列トライの約26倍です。どちらも、語の文字そのものより大きくなりました。

この値は、使っている部分だけを数えたものです。`std::vector`の余りや、メモリーを確保するための管理情報は含みません。ハッシュ表などの大きさは**未計測**です。

### 語を1つ探す

辞書にある語を、加えた順とは違う順で探します。単位はナノ秒です。

<!-- bench: 14-trie.json ns trie_hit/{c}/{r} syllable/1000,syllable/10000,syllable/100000,random/10000 array,sorted,hash,map,binary -->
| 語 | 配列トライ | 整列トライ | ハッシュ表 | `std::map` | 整列した配列 |
|---|---|---|---|---|---|
| 音節の語、1,000語 | 8.93（2.0%） | 39.3（2.1%） | 9.56（3.0%） | 95.0（1.8%） | 85.7（1.7%） |
| 音節の語、10,000語 | 25.7（1.7%） | 85.8（4.9%） | 19.0（1.1%） | 165（4.1%） | 136（1.0%） |
| 音節の語、100,000語 | 83.8（7.4%） | 151（7.4%） | 26.1（3.1%） | 270（11.0%） | 179（2.8%） |
| ランダムな語、10,000語 | 52.6（5.1%） | 89.5（1.6%） | 15.0（1.8%） | 135（1.2%） | 101（2.3%） |

**事実。**

- 1,000語では、配列トライとハッシュ表がほぼ同じ時間だった
- 100,000語では、ハッシュ表が配列トライの3倍以上、整列トライの5倍以上の速さだった
- 配列トライの時間は、1,000語から100,000語で約9倍になった。文字数は1.2倍にもなっていない
- 整列トライは、1,000語では`std::map`や並べ替えた配列の2倍以上の速さだった。10,000語以上では、差は2倍未満だった

計算量には`n`が出てこないのに、語が増えると遅くなりました。大きさの表から計算すると、配列トライは、1,000語で約4.4 MB、100,000語で約268 MBです。このCPUのL3キャッシュは30 MiBです。

**推測。** トライは、1文字進むたびに、離れた場所にあるノードを読みます。ノードがキャッシュに入りきらなくなると、そのたびにメモリーを待つことになります。ハッシュ表は、語の全体から場所を1回で計算するので、待つ回数が少ないのでしょう。キャッシュに入らなかった回数は、計測していません。

辞書にない語では、トライに有利な点があります。

<!-- bench: 14-trie.json ns trie_miss/{c}/{r} syllable/10000,random/10000 array,sorted,hash,map,binary -->
| 語（辞書にない） | 配列トライ | 整列トライ | ハッシュ表 | `std::map` | 整列した配列 |
|---|---|---|---|---|---|
| 音節の語、10,000語 | 18.6（1.5%） | 79.1（1.7%） | 16.0（3.6%） | 161（1.1%） | 129（1.9%） |
| ランダムな語、10,000語 | 9.56（1.7%） | 67.9（2.9%） | 15.1（2.7%） | 135（1.2%） | 99.0（1.9%） |

ランダムな語では、配列トライの時間が、ある語を探すときの5分の1以下になりました。先頭の数文字で子がなくなり、そこで終われるからです。ただし、ハッシュ表との差は2倍未満です。

### 接頭辞を使う

10,000語の音節の語で比べます。「集める」は、4文字の接頭辞で始まる語をすべて返します。結果は平均約10語です。「最長の語」は、2つの語をつなげた文字列の先頭から、最も長い語を探します。単位はナノ秒です。

<!-- bench: 14-trie.json ns {c}/{r}/syllable/10000 array,sorted,binary trie_prefix -->
| 方法 | 集める |
|---|---|
| 配列トライ | 3,730（4.6%） |
| 整列トライ | 634（1.3%） |
| 整列した配列 | 300（1.4%） |

<!-- bench: 14-trie.json ns {c}/{r}/syllable/10000 array,sorted,hash trie_longest -->
| 方法 | 最長の語 |
|---|---|
| 配列トライ | 62.4（3.9%） |
| 整列トライ | 108（1.0%） |
| ハッシュ表 | 88.1（0.7%） |

**事実。**

- 語を集めるのは、**並べ替えた配列が最も速く**、整列トライの約2倍、配列トライの約12倍だった
- 最長の語では、3つの差は2倍未満だった

並べ替えた配列では、同じ接頭辞の語が隣どうしに並びます。最初の1つを見つければ、後は順に読むだけです。配列トライは、訪ねるノードごとに256個の欄を全部調べるので、集める仕事に向きません。

ハッシュ表で最長の語を探すときは、長いほうから順に、あらゆる長さを試しました。辞書の最も長い語が長くなると、試す回数も増えます。

### 作る時間

10,000語を、空の状態からすべて加える時間です。単位はミリ秒です。

<!-- bench: 14-trie.json ms {c}/{r}/syllable/10000 array,sorted,hash,map,binary trie_build -->
| 方法 | 作る |
|---|---|
| 配列トライ | 20.7（2.4%） |
| 整列トライ | 2.43（1.6%） |
| ハッシュ表 | 0.623（1.8%） |
| `std::map` | 1.93（5.4%） |
| 整列した配列 | 1.83（1.4%） |

配列トライは、ハッシュ表の約33倍の時間がかかりました。使わない欄も含めて、すべてのノードを0で埋めます。

## 14.7 いつ使うのか

この結果からは、「トライは速い辞書だ」とは言えません。まず、標準の道具で足りるかを考えます。

| したいこと | 最初に試すもの |
|---|---|
| 語が辞書にあるかを調べる | `std::unordered_map` |
| 接頭辞で始まる語を集める。辞書は変わらない | 並べ替えた`std::vector`の二分探索 |

トライが向いているのは、次のような場面です。

- **1文字ずつ届く入力**に合わせて、候補を絞り込む。今のノードを覚えておけば、続きから進められる
- **接頭辞で探しながら、語も加える。** 並べ替えた配列では、途中に語を入れるたびに、後ろの要素を動かす必要がある
- **ほかのアルゴリズムの土台にする。** 次の章のAho-Corasick法は、トライの上で動く

子の持ち方は、次のように選びます。

- ノードが少なく、子を引く速さが大切なら、配列
- ノードが多い、またはノードの子を順に訪ねることが多いなら、整列

## まとめ

- トライは、共通する接頭辞を1回だけ持つ木である
- 1文字ずつたどるので、接頭辞の検索や、最も長い語の検索ができる
- 子の表を大きくすると速く引けるが、メモリーを使い、ノードが増えると遅くなった
- 語を丸ごと探すだけなら、ハッシュ表のほうが向いている

次の第15章では、トライに第6章の考え方を組み合わせます。1つのテキストの中から、辞書のすべての語を、**1回の走査で**見つけます。

## 練習問題

1. **（手で追う）** `to`、`tea`、`ted`、`ten`、`in`、`inn`を入れたトライを描き、根を含むノードの数を数えてください。
2. **（コードを変える）** `longest_prefix`を使い、文を辞書の語に区切る関数を書いてください。いつも最も長い語を取ります。辞書にない文字は、1バイトずつ切り出します。
3. **（コードを変える）** ノードが「最初の子」と「次の兄弟」の番号だけを持つトライを作ってください。ノード1つは、何バイトになるでしょうか。
4. **（計測して考える）** 練習問題3のトライは、10,000語の音節の語で、1語あたり何バイトになるでしょうか。大きさの表から計算してください。また、検索の時間を予想してから測ってください。

解答例は[巻末](answers.md#第14章-トライ)にあります。

## 参考文献

1. Edward Fredkin. "Trie memory". *Communications of the ACM*, 3(9):490–499, 1960. <https://doi.org/10.1145/367390.367400>
