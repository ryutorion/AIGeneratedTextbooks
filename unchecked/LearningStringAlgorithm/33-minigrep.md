# 第33章 minigrepを作る

第8部は、総仕上げです。これまでの部品を組み合わせて、ファイルから文字列を探すコマンド`minigrep`を作ります。

部品は、もうそろっています。難しいのは、**どれを、いつ使うか**です。利用者は「KMP法で探したい」とは言いません。「この言葉を含む行を見せて」と言うだけです。条件を見て、合う道具を選ぶのは、作る側の仕事です。

章を終えると、次のことができるようになります。

- 検索の条件から、エンジンを選ぶ仕組みを作れる
- 別々に作った部品を、同じ使い方にそろえられる
- コマンドを、画面やファイルなしでテストできる形に作れる

## 33.1 作るもの

```
使い方: minigrep [-E] [-n] [-c] パターン [ファイル...]
        minigrep [-E] [-n] [-c] -e パターン [-e パターン...] [ファイル...]
```

ファイルを1行ずつ調べ、パターンを含む行を表示します。

| オプション | 意味 |
|---|---|
| `-E` | パターンを正規表現とみなす |
| `-e` | パターンを指定する。何回でも使え、どれか1つを含めば一致 |
| `-n` | 行番号を付ける |
| `-c` | 一致した行の数だけを表示する |
| `--simple` | 1行ずつ調べる。次の章の速い方法と比べるため |

ファイルを指定しなければ、標準入力を読みます。Release構成でビルドすると、`out/release/apps/minigrep/minigrep.exe`ができます。この本のコードから、`enum class`の定義を探してみます。

```powershell
.\out\release\apps\minigrep\minigrep.exe -n -E "^enum class [A-Z]" include/stralgo/regex_ast.hpp include/stralgo/regex_nfa.hpp include/stralgo/diff.hpp
```

```
include/stralgo/regex_ast.hpp:24:enum class Kind {
include/stralgo/regex_nfa.hpp:18:enum class Step {
include/stralgo/diff.hpp:17:enum class Kind { keep, erase, insert };
```

## 33.2 条件からエンジンを選ぶ

これまでの計測の結論を、選び方の規則にします。

| 条件 | エンジン | 理由 |
|---|---|---|
| 固定文字列が1つ | 標準の`find` | 普通の入力で最も速かった（第11、12章） |
| 固定文字列が2つ以上 | Aho-Corasick法 | テキストを1回読めば、すべてを調べられる（第15章） |
| 正規表現 | 遅延DFA | 1文字を表引き1回で進み、最悪の場合の時間も保証できる（第30章） |

第15章の計測では、パターンが8個から64個の間で、Aho-Corasick法が`find`の繰り返しを追い抜きました。だから、2個や3個なら、`find`を繰り返すほうが速いはずです。それでも、最初は規則を単純にしておきます。規則を増やすかどうかは、計測してから決めます。

もう1つ、見逃せない場合があります。`-E`が付いていても、`abc`のように、**特別な記号を使っていない**パターンなら、固定文字列と同じです。第30章の計測では、文字だけのパターンなら、`std::regex`がDFAより約20倍速い場合もありました。文字だけのパターンには、専用の検索が向いています。そこで、エンジンを選ぶ前に、固定文字列に直せるかを調べます。

```mermaid
graph TD
    p["パターン"] --> e{"-Eがある？"}
    e -- はい --> l{"文字だけ？"}
    l -- いいえ --> d["遅延DFA"]
    l -- はい --> n{"いくつ？"}
    e -- いいえ --> n
    n -- 1つ --> f["標準のfind"]
    n -- 2つ以上 --> a["Aho-Corasick法"]
```

## 33.3 使い方をそろえる

3つのエンジンは、作り方も中身も違います。検索する側から見て必要なのは、「この行に一致するか」だけです。そこで、どれにも`matches`という関数を持たせます。

`apps/minigrep/matcher.hpp`

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 1つの固定文字列。標準のfindを使う。
class FixedMatcher {
public:
    explicit FixedMatcher(std::string pattern) : pattern_(std::move(pattern)) {}

    bool matches(std::string_view line) const {
        return line.contains(pattern_);
    }

private:
    std::string pattern_;
};
```

`contains`は、C++23で`std::string_view`に加わった関数です。

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 2つ以上の固定文字列。Aho-Corasick法を使う。
class ManyMatcher {
public:
    explicit ManyMatcher(const std::vector<std::string>& patterns)
        : searcher_(patterns) {}

    bool matches(std::string_view line) const {
        return searcher_.find_first(line, 0).has_value();
    }

private:
    stralgo::aho_corasick::TableSearcher searcher_;
};
```

第15章の`TableSearcher`は、すべての一致を集める関数しか持っていませんでした。1行に一致するかを知るには、最初の1つで止まれば十分です。そのための関数を加えました。

`include/stralgo/aho_corasick.hpp`

<!-- file: include/stralgo/aho_corasick.hpp -->
```cpp
    // from以降で、最初に終わる一致の、最後の文字の位置を返す。
    std::optional<std::size_t> find_first(std::string_view text,
                                          std::size_t from) const {
        NodeId node = 0;
        for (std::size_t i = from; i < text.size(); ++i) {
            node = next_[node * std::size_t{256} + to_index(text[i])];
            if (matches_begin_[node] != matches_begin_[node + 1]) {
                return i;
            }
        }
        return std::nullopt;
    }
```

`apps/minigrep/matcher.hpp`

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 正規表現。DFAを使う。覚えた状態を次の行でも使うので、constではない。
class RegexMatcher {
public:
    explicit RegexMatcher(const regex::Node& root) : dfa_(root) {}

    bool matches(std::string_view line) {
        return dfa_.is_match(line);
    }

private:
    regex::DfaMatcher dfa_;
};
```

3つのうち**どれか1つ**を持つ型を作ります。

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
using Matcher = std::variant<FixedMatcher, ManyMatcher, RegexMatcher>;
```

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
inline bool matches(Matcher& matcher, std::string_view line) {
    return std::visit([&](auto& engine) { return engine.matches(line); }, matcher);
}
```

`std::variant`は、並べた型のうち、どれか1つの値を持ちます。`std::visit`は、いま持っている値を取り出して、関数に渡します。引数が`auto&`なので、3つの型それぞれのための処理を、コンパイラーが作ります。

基底クラスと仮想関数で書くこともできます。ここでは、エンジンの種類がこの3つに決まっていて、後から外部の人が加えることもないので、`variant`を選びました。

## 33.4 選ぶ

まず、正規表現を固定文字列に直せるかを調べます。構文木が、1文字だけの集合を並べたものなら、直せます。

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 正規表現が、決まった文字を並べただけのものなら、その文字列を返す。
inline std::optional<std::string> as_literal(const regex::Node& node) {
    if (const auto c = single_byte(node)) {
        return std::string(1, *c);
    }
    if (node.kind != regex::Kind::concat) {
        return std::nullopt;
    }
    std::string literal;
    for (const regex::Node& child : node.children) {
        const auto c = single_byte(child);
        if (!c) {
            return std::nullopt;
        }
        literal += *c;
    }
    return literal;
}
```

文字列のままで`*`や`.`があるかを調べる方法では、`a\.c`のような書き方を正しく扱えません。第28章で構文木を作ってあるので、`\.`も、ただの1文字として見えます。

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 正規表現がすべて固定文字列なら、固定文字列として探すように直す。
inline std::expected<Options, std::string> simplify(Options options) {
    if (!options.is_regex) {
        return options;
    }
    std::vector<std::string> literals;
    for (const std::string& pattern : options.patterns) {
        const auto root = parse_patterns({pattern});
        if (!root) {
            return std::unexpected(root.error());
        }
        const auto literal = as_literal(*root);
        if (!literal) {
            return options;
        }
        literals.push_back(*literal);
    }
    options.patterns = std::move(literals);
    options.is_regex = false;
    return options;
}
```

1つでも本当の正規表現が混ざっていれば、直さずに返します。

<!-- file: apps/minigrep/matcher.hpp -->
```cpp
// 条件に合うエンジンを選ぶ。
inline std::expected<Matcher, std::string> make_matcher(const Options& options) {
    if (options.is_regex) {
        const auto root = parse_patterns(options.patterns);
        if (!root) {
            return std::unexpected(root.error());
        }
        return RegexMatcher(*root);
    }
    // 空のパターンは、どの行にも一致する。
    if (std::ranges::contains(options.patterns, "")) {
        return FixedMatcher("");
    }
    if (options.patterns.size() == 1) {
        return FixedMatcher(options.patterns.front());
    }
    return ManyMatcher(options.patterns);
}
```

正規表現が複数あるときは、`parse_patterns`が、全部を「選択」の構文木1つにまとめます。`a|b|c`と書いたのと同じです。DFAを1つ動かすだけで、すべてを調べられます。

空のパターンは、どの行にも一致します。第15章の`TableSearcher`は空の文字列を受け付けないので、先に取り除きます。

## 33.5 行に分ける

`apps/minigrep/grep.hpp`

<!-- file: apps/minigrep/grep.hpp -->
```cpp
// beginから始まる行を取り出す。行の終わりは、LFかCRLF。
inline Line line_at(std::string_view text, std::size_t begin) {
    const std::size_t end = text.find('\n', begin);
    if (end == std::string_view::npos) {
        return {text.substr(begin), text.size()};
    }
    std::string_view line = text.substr(begin, end - begin);
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return {line, end + 1};
}
```

Windowsのテキストは、行の終わりがCRとLFの2文字です。CRを行に残すと、`abc$`が一致しなくなってしまいます。

<!-- file: apps/minigrep/grep.hpp -->
```cpp
// 1行ずつ取り出して調べ、一致した行をvisit(行番号, 行)に渡す。
template <class Visit>
void grep_by_line(std::string_view text, Matcher& matcher, Visit visit) {
    std::size_t number = 1;
    for (std::size_t at = 0; at < text.size(); ++number) {
        const Line line = line_at(text, at);
        if (matches(matcher, line.text)) {
            visit(number, line.text);
        }
        at = line.next;
    }
}
```

一致した行をどうするかは、呼び出す側が`visit`で決めます。表示するのか、数えるのか、テスト用に集めるのかを、この関数は知りません。

ファイルは、先に全部をメモリーに読み込みます。簡単ですが、メモリーより大きいファイルは扱えません。

## 33.6 組み立てる

コマンドの本体は、`main`ではなく`run`に書きます。入力と出力を**引数で受け取る**ので、テストからは、文字列を入力にして呼び出せます。

`apps/minigrep/run.hpp`

<!-- file: apps/minigrep/run.hpp -->
```cpp
// プログラムの本体。入出力を引数で受け取り、テストから呼べるようにする。
inline int run(const Options& given, std::istream& in, std::ostream& out,
               std::ostream& err) {
    const auto options = simplify(given);
    if (!options) {
        err << "minigrep: " << options.error() << '\n';
        return exit_failed;
    }
    auto matcher = make_matcher(*options);
    if (!matcher) {
        err << "minigrep: " << matcher.error() << '\n';
        return exit_failed;
    }
    const Prefilter prefilter(*options);
    std::size_t count = 0;
    bool has_error = false;
    const auto search = [&](std::istream& input, std::string_view prefix) {
        std::string output;
        count +=
            search_text(read_all(input), prefix, *options, prefilter, *matcher, output);
        out.write(output.data(), static_cast<std::streamsize>(output.size()));
    };
    if (options->files.empty()) {
        search(in, "");
    }
    for (const std::string& name : options->files) {
        std::ifstream file(std::filesystem::path(name), std::ios::binary);
        if (!file) {
            // 読めないファイルがあっても、残りは調べる。
            err << "minigrep: 開けない: " << name << '\n';
            has_error = true;
            continue;
        }
        search(file, options->files.size() > 1 ? name + ":" : "");
    }
    return has_error ? exit_failed : count > 0 ? exit_found : exit_not_found;
}
```

`grep`と同じく、終了コードにも意味を持たせます。見つかれば0、見つからなければ1、誤りがあれば2です。ほかのコマンドと組み合わせるときに使われます。

途中に出てくる`Prefilter`と、`--simple`を付けない場合の処理は、次の章で説明します。

### Windowsで日本語を扱う

`main`には、引数を読んで`run`を呼ぶことのほかに、Windowsのための準備があります。

`apps/minigrep/main.cpp`

<!-- file: apps/minigrep/main.cpp -->
```cpp
    ConsoleSetup() {
        SetConsoleOutputCP(CP_UTF8);
        // 改行を変換せず、バイトのまま読み書きする。
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
    }
```

- `SetConsoleOutputCP`で、画面の文字コードをUTF-8にする。終わるときに元に戻す
- `_setmode`で、標準入出力の改行の変換を止める。バイトのまま読み書きする

引数とファイル名は、`minigrep.manifest`という設定ファイルで、UTF-8として受け取るようにします［1］。この設定がないと、`main`の`argv`は、そのパソコンの設定に合わせた文字コードになります。日本語のWindowsの多くではShift_JISに近いものなので、UTF-8のファイルの中から見つけられません。

## 33.7 テストする

2種類のテストを書きます。

**エンジンの選択。** 答えが正しくても、遅いエンジンが選ばれていたら、気づけません。どれが選ばれたかも確かめます。

`tests/minigrep_test.cpp`

<!-- file: tests/minigrep_test.cpp -->
```cpp
// 条件ごとに、意図したエンジンが選ばれることを確かめる。
TEST(MinigrepMatcher, ChoosesEngine) {
    const auto choose = [](std::vector<std::string> patterns, bool is_regex) {
        const auto options =
            minigrep::simplify(make_options(std::move(patterns), is_regex));
        return minigrep::make_matcher(options.value()).value();
    };
    using minigrep::FixedMatcher;
    using minigrep::ManyMatcher;
    using minigrep::RegexMatcher;
    EXPECT_TRUE(std::holds_alternative<FixedMatcher>(choose({"a.c"}, false)));
    EXPECT_TRUE(std::holds_alternative<FixedMatcher>(choose({"abc"}, true)));
    EXPECT_TRUE(std::holds_alternative<FixedMatcher>(choose({"a\\.c"}, true)));
    EXPECT_TRUE(std::holds_alternative<FixedMatcher>(choose({"a", ""}, false)));
    EXPECT_TRUE(std::holds_alternative<ManyMatcher>(choose({"abc", "de"}, false)));
    EXPECT_TRUE(std::holds_alternative<ManyMatcher>(choose({"abc", "de"}, true)));
    EXPECT_TRUE(std::holds_alternative<RegexMatcher>(choose({"a.c"}, true)));
    EXPECT_TRUE(std::holds_alternative<RegexMatcher>(choose({"abc", "d*"}, true)));
}
```

**結果の正しさ。** 正解役は、`std::getline`で行に分け、`find`と第29章のNFAで調べます。短いテキストとランダムなテキストの両方で比べました。改行だけの行、最後に改行がない行、CRLFを必ず含めています。

`run`のテストでは、日本語の検索、行番号、件数、開けないファイルがある場合の終了コードを確かめました。

コードを11通りに壊すと、すべて見つかりました。この中には、次の章の速い方法を壊したものも含みます。

| 壊し方 | 結果 |
|---|---|
| CRを取り除かない | 見つけた |
| 1つでも固定文字列があれば、正規表現ではないとみなす | 見つけた |
| 読み込んだ内容を、いつも先頭に書く | 200 KBのファイルのテストが見つけた |
| ファイルが1つでも、名前を付ける | 見つけた |
| 次の章の7通り（34.6節） | 見つけた |

実際のコマンドとしても動かし、日本語のフォルダーにある日本語の名前のファイルから、日本語を探せることを確かめました。ただし、このパソコンは、Windows全体の文字コードがもともとUTF-8に設定されています。Shift_JISの設定のパソコンで、`minigrep.manifest`の効果を確かめることは、**していません**。

## 33.8 いつ使うのか

`minigrep`は、学ぶための道具です。普段の仕事には、`grep`、`findstr`、ripgrepのような、よく使われているものを使います。次のような機能がないからです。

- 大文字と小文字を区別しない検索（第32章の`match_key`を使えば加えられる）
- フォルダーの中をまとめて探す機能（練習問題2）
- 画像などのバイナリーファイルを見分けて、飛ばす機能
- メモリーより大きいファイル

一方で、**条件を見てエンジンを選び、同じ形で使う**という作りは、ほかのプログラムでも役に立ちます。

## まとめ

- 計測の結論を、エンジンを選ぶ規則にする
- 選ぶ前に、簡単な形に直せないかを調べる
- 使う側に必要な操作だけを決め、部品の使い方をそろえる
- 入出力を引数で受け取れば、コマンドもテストできる
- 結果だけでなく、どのエンジンが選ばれたかもテストする

これで動きました。次の第34章では、どこが遅いのかを計測し、速くします。

## 練習問題

1. **（コードを変える）** 一致**しない**行を表示する`-v`のための関数を、`grep_by_line`を参考にして書いてください。
2. **（コードを変える）** フォルダーの名前が指定されたら、その下のすべてのファイルを調べるようにしてください。
3. **（考える）** `-e a -e ab`のように、一方がもう一方を含むパターンは、減らせます。どちらを残せばよいでしょうか。
4. **（計測して考える）** パターンが2つか3つのとき、`find`の繰り返しに変えると速くなるでしょうか。第15章の表から予想してください。

解答例は[巻末](answers.md#第33章-minigrepを作る)にあります。

## 参考文献

1. Microsoft Learn. "Use UTF-8 code pages in Windows apps". <https://learn.microsoft.com/windows/apps/design/globalizing/use-utf8-code-page>
