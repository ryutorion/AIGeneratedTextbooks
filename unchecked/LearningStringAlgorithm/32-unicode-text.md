# 第32章 正規化、大文字小文字、書記素クラスター

`が`を検索したのに、画面に見えている`が`が見つかりません。`か`を検索すると、画面には`か`がないのに、見つかってしまいます。検索のコードは、間違っていません。

第4章で見たように、同じに見える文字に、複数の表し方があるからです。第13章では、日本語の回文をコードポイントで調べましたが、それでも「1文字」とは限らないと書きました。

この章では、「**同じ文字とは何か**」の基準を、目的に合わせて選べるようにします。

章を終えると、次のことができるようになります。

- 正規化で、表し方の違いをそろえられる
- 大文字と小文字の違いをなくして比べられる
- 利用者が見る「1文字」で、テキストを区切れる
- どの処理がどの違いをなくすのかを説明できる

## 32.1 同じ、の段階

| 見た目 | コードポイント | UTF-8のバイト数 | コードポイントの数 | 書記素クラスターの数 |
|---|---|---|---|---|
| が | U+304C | 3 | 1 | 1 |
| が | U+304B U+3099 | 6 | 2 | 1 |
| é | U+00E9 | 2 | 1 | 1 |
| 👨‍👩‍👧 | U+1F468 U+200D U+1F469 U+200D U+1F467 | 18 | 5 | 1 |
| 🇯🇵 | U+1F1EF U+1F1F5 | 8 | 2 | 1 |
| （改行） | U+000D U+000A | 2 | 2 | 1 |

どれも、利用者から見れば1文字です。（最後は、WindowsのテキストのCRとLFの2つからなる改行です。）

「同じ」の基準は、1つではありません。

| 基準 | `が`と`か`+濁点 | `A`と`a` | 使う場面 |
|---|---|---|---|
| バイトが同じ | 違う | 違う | ファイルの比較、パスワード |
| 正規化して同じ | 同じ | 違う | 名前や文書の比較 |
| 正規化し、大文字小文字もそろえて同じ | 同じ | 同じ | 検索 |

どれが正しいかではなく、**何をしたいか**で選びます。

## 32.2 データで決まっている

文字の性質は、計算では求められません。「`が`は`か`と濁点に分けられる」という情報は、Unicodeのデータファイルにあります。この本では、Unicode 18.0.0の公式ファイルを`third_party/unicode/18.0.0/`に同梱し、`scripts/make-unicode-tables.py`で、C++の表`src/unicode_tables.cpp`に変換しました。

生成したファイルを手で直してはいけません。Unicodeは毎年のように更新されるので、元のデータを差し替えて、スクリプトを実行し直します。

性質は、同じ値が続く**範囲**にまとめると、約111万個のコードポイントが2,460個の範囲になります。

`include/stralgo/unicode_tables.hpp`

<!-- file: include/stralgo/unicode_tables.hpp -->
```cpp
struct Properties {
    std::uint8_t combining_class;  // 結合文字を並べる順序。0なら並べ替えない。
    Break grapheme_break;
    Conjunct conjunct;
    bool is_pictographic;  // 絵文字など。
};
```

<!-- file: include/stralgo/unicode_tables.hpp -->
```cpp
// firstから、次の範囲の直前までが、同じ性質を持つ。
struct PropertyRange {
    char32_t first;
    Properties properties;
};
```

`include/stralgo/unicode_text.hpp`

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
inline Properties properties(char32_t c) {
    const auto next = std::ranges::upper_bound(property_ranges, c, std::less{},
                                               &PropertyRange::first);
    return std::prev(next)->properties;
}
```

`std::ranges::upper_bound`の最後の引数は、要素の**どの部分を比べるか**を指定します。C++20の範囲アルゴリズムの機能で、**射影**と呼びます。「`c`より大きい値で始まる、最初の範囲」を二分探索し、その1つ前を返します。

## 32.3 部品に分ける：NFD

表し方をそろえる方法の1つは、**分けられるものを、すべて分ける**ことです。この形を**NFD**と呼びます［1］。

`が`（U+304C）は、`か`（U+304B）と濁点（U+3099）に分かれます。分けた結果が、さらに分けられることもあります。ベトナム語の`ệ`（U+1EC7）は、U+0065 U+0323 U+0302の3つになります。

ここで、もう1つ問題があります。`e`に、下の点と上の山形を付けるとき、**どちらを先に書いても、見た目は同じ**です。そこで、結合文字には**結合クラス**という番号が決められていて、番号の順に並べ替えます。

| | 並び | 結合クラス |
|---|---|---|
| 入力 | U+0065 U+0302 U+0323 | 0、230、220 |
| 並べ替えた後 | U+0065 U+0323 U+0302 | 0、220、230 |

番号が**同じ**結合文字は、並べ替えません。同じ場所に付くので、順序が違えば、見た目も違うからです。だから、並べ替えには、同じ値の順序を保つ**安定ソート**を使います。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// すべてを部品に分け、結合文字を決まった順序に並べる。
inline std::u32string to_nfd(std::u32string_view text) {
    std::u32string result;
    result.reserve(text.size());
    for (const char32_t c : text) {
        append_decomposed(result, c);
    }
    const auto order = [](char32_t c) { return properties(c).combining_class; };
    for (auto first = result.begin(); first != result.end();) {
        if (order(*first) == 0) {
            ++first;
            continue;
        }
        const auto last = std::find_if(first, result.end(),
                                       [&](char32_t c) { return order(c) == 0; });
        // 同じ値の文字どうしは、元の順序を保つ。
        std::ranges::stable_sort(first, last, std::less{}, order);
        first = last;
    }
    return result;
}
```

ハングルの音節は11,172個ありますが、部品から規則的に作られているので、表を使わずに計算で分けます。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// cを、これ以上分けられない部品にして、textの末尾に加える。
inline void append_decomposed(std::u32string& text, char32_t c) {
    if (c >= hangul::syllable && c < hangul::syllable + hangul::count) {
        const char32_t index = c - hangul::syllable;
        text += hangul::l + index / (hangul::v_count * hangul::t_count);
        text += hangul::v + index / hangul::t_count % hangul::v_count;
        if (index % hangul::t_count != 0) {
            text += hangul::t + index % hangul::t_count;
        }
        return;
    }
    const auto found =
        std::ranges::lower_bound(decompositions, c, std::less{}, &Decomposition::from);
    if (found == decompositions.end() || found->from != c) {
        text += c;
        return;
    }
    append_decomposed(text, found->first);
    if (found->second != 0) {
        append_decomposed(text, found->second);
    }
}
```

## 32.4 まとめ直す：NFC

逆に、**まとめられるものを、すべてまとめた**形が**NFC**です。`か`と濁点は、`が`の1つになります。普通に入力した日本語は、ほとんどがNFCの形をしています。

まとめるときも、先にNFDにします。順序がそろっていないと、まとめられるかどうかを正しく判断できないからです。その後、前から順に、直前の「結合文字ではない文字」とまとめられるかを調べます。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// 部品に分けた後で、まとめられるものをまとめる。
inline std::u32string to_nfc(std::u32string_view text) {
    std::u32string result = to_nfd(text);
    std::optional<std::size_t> starter;  // 直前の、結合文字ではない文字の位置。
    int previous = 0;                    // starterの後に残った、最後の文字の順序。
    std::size_t size = 0;
    for (const char32_t c : result) {
        const int order = properties(c).combining_class;
        // 間に、cと同じか後ろの順序の文字があれば、まとめられない。
        const bool blocked = starter && *starter + 1 != size && previous >= order;
        if (starter && !blocked) {
            if (const auto composed = compose(result[*starter], c)) {
                result[*starter] = *composed;
                continue;
            }
        }
        if (order == 0) {
            starter = size;
        }
        previous = order;
        result[size++] = c;
    }
    result.resize(size);
    return result;
}
```

`blocked`は、間に邪魔な文字があることを表します。結合クラスが同じ文字を飛び越えてまとめると、見た目の順序が変わってしまうからです。

NFCにしても、必ず1つのコードポイントになるわけではありません。まとめた文字がUnicodeになければ、分かれたままです。たとえば、`か`に半濁点を付けた鼻濁音の文字は、2つのままです。

### 半角と全角は、別の話

`ｶ`（半角）と`カ`、`１`と`1`は、NFCでもNFDでも区別されたままです。これらもそろえるには、**NFKC**という、もっと強い正規化があります。`①`が`1`になるなど、意味のある違いも失うので、保存する文章には向きません。検索のための形を作るときに使います。この本では扱いません。

## 32.5 大文字と小文字

比べるために、大文字と小文字の違いをなくすことを、**ケースフォールディング**と呼びます。Unicodeのデータには、そのための専用の表があります［2］。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// 大文字と小文字の区別をなくす。1文字が1文字になる規則だけを使う。
inline char32_t fold_case(char32_t c) {
    const auto found = std::ranges::lower_bound(folds, c, std::less{}, &Fold::from);
    return found != folds.end() && found->from == c ? found->to : c;
}
```

「小文字に変える」のとは、少し違います。ギリシャ文字の`Σ`には、小文字が2つ（`σ`と、単語の最後で使う`ς`）あります。フォールディングでは、3つとも`σ`になります。

このコードは、1文字が1文字になる規則だけを使っています。`ß`と`ss`を同じとみなす規則は、文字数が変わるので、含めていません。また、トルコ語の`I`のように、言語によって規則が変わる文字もあります。

## 32.6 1文字の区切り：書記素クラスター

利用者が見る「1文字」に近いまとまりを、**書記素クラスター**と呼びます。公式の規則は、「この2つの間では区切らない」という形で書かれています［3］。主なものは、次のとおりです。

| 規則 | 区切らない場所 | 例 |
|---|---|---|
| GB3 | CRとLFの間 | Windowsの改行 |
| GB6〜8 | ハングルの部品の間 | |
| GB9 | 結合文字と、つなぐ文字の前 | `か`+濁点 |
| GB9c | インドの文字などで、子音を結び付ける記号の後 | |
| GB11 | 絵文字、つなぐ文字、絵文字、と続く間 | 家族の絵文字 |
| GB12、13 | 国旗の1文字目と2文字目の間 | 🇯🇵 |

どの規則にも当てはまらなければ、区切ります。

国旗は、`J`と`P`に当たる特別な文字を並べたものです。何個も並んでいるときは、前から2つずつ組にします。**直前の1文字を見るだけでは決められず**、何番目かを覚えておく必要があります。

`GraphemeBreaker`は、判断に必要なことだけを覚えながら、1文字ずつ進みます。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
    // 規則の番号は、UAX #29（Unicode 18.0.0）による。
    bool is_break(const Properties& now) const {
        const Break next = now.grapheme_break;
        if (previous_ == Break::cr && next == Break::lf) {
            return false;  // GB3
        }
        if (is_control(previous_) || is_control(next)) {
            return true;  // GB4、GB5
        }
        switch (next) {
            case Break::extend:
            case Break::zwj:
            case Break::spacingmark:
                return false;  // GB9、GB9a
            case Break::l:
            case Break::lv:
            case Break::lvt:
                if (previous_ == Break::l) {
                    return false;  // GB6
                }
                break;
            case Break::v:
                if (previous_ == Break::l || previous_ == Break::v ||
                    previous_ == Break::lv) {
                    return false;  // GB6、GB7
                }
                break;
            case Break::t:
                if (previous_ == Break::v || previous_ == Break::t ||
                    previous_ == Break::lv || previous_ == Break::lvt) {
                    return false;  // GB7、GB8
                }
                break;
            case Break::regional_indicator:
                if (is_odd_indicator_) {
                    return false;  // GB12、GB13
                }
                break;
            default:
                break;
        }
        if (previous_ == Break::prepend) {
            return false;  // GB9b
        }
        if (is_linked_ && now.conjunct == Conjunct::consonant) {
            return false;  // GB9c
        }
        return !(is_joined_ && now.is_pictographic);  // GB11、GB999
    }
```

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
    // 次の判断に必要なことだけを覚える。
    void update(const Properties& now) {
        const Break next = now.grapheme_break;
        is_joined_ = is_picture_ && next == Break::zwj;
        is_picture_ = now.is_pictographic || (is_picture_ && next == Break::extend);
        is_linked_ = now.conjunct == Conjunct::linker ||
                     (is_linked_ && now.conjunct == Conjunct::extend);
        is_odd_indicator_ = next == Break::regional_indicator && !is_odd_indicator_;
        previous_ = next;
        is_first_ = false;
    }
```

規則は版によって変わります。この本を書いているときに公式の文書を確かめたところ、GB9cは、18.0.0で簡単な形に変わっていました。古い知識だけで書いていれば、間違えていたところです。

## 32.7 文字として探す

道具がそろったので、最初の問題に戻ります。

`か`+濁点の中から、`か`が見つかってしまう問題は、正規化だけでは解決しません。NFDにそろえると、いつも見つかるようになってしまいます。NFCなら見つかりませんが、1つにまとめられない文字では、同じ問題が残ります。

本当にしたいのは、**1文字と1文字を比べる**ことです。そこで、両方を書記素クラスターに分け、それぞれを「比べるための形」に直して、列として探します。

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// 表し方と、大文字と小文字の違いをなくした、比べるための形。
inline std::u32string match_key(std::string_view text) {
    std::u32string key = to_nfd(utf8::decode(text));
    std::ranges::transform(key, key.begin(), fold_case);
    return key;
}
```

<!-- file: include/stralgo/unicode_text.hpp -->
```cpp
// 書記素クラスターを1文字とみなして、最初の一致を探す。
inline std::optional<TextMatch> find_text(std::string_view text,
                                          std::string_view pattern) {
    const auto clusters = split_graphemes(text);
    std::vector<std::u32string> wanted;
    for (const std::string_view cluster : split_graphemes(pattern)) {
        wanted.push_back(match_key(cluster));
    }
    const auto found =
        std::ranges::search(clusters, wanted, std::equal_to{}, match_key);
    if (wanted.empty()) {
        return TextMatch{0, 0};
    }
    if (found.empty()) {
        return std::nullopt;
    }
    const std::string_view last = *std::prev(found.end());
    return TextMatch{static_cast<std::size_t>(found.begin()->data() - text.data()),
                     static_cast<std::size_t>(last.data() + last.size() - text.data())};
}
```

`std::ranges::search`にも射影を渡せます。テキストのクラスターは、比べるときに初めて`match_key`で変換されます。

返す位置は、**元のテキスト**の位置です。正規化したテキストの位置を返すと、元のテキストでは、ずれた場所を指してしまいます。

`tests/unicode_text_test.cpp`

<!-- file: tests/unicode_text_test.cpp -->
```cpp
TEST(UnicodeText, FindText) {
    const std::string decomposed = "めか\u3099ね";
    EXPECT_EQ(unicode::find_text(decomposed, "が"), (TextMatch{3, 9}));
    // バイトでは見つかる「か」が、文字としては存在しない。
    EXPECT_NE(decomposed.find("か"), std::string::npos);
    EXPECT_EQ(unicode::find_text(decomposed, "か"), std::nullopt);
    EXPECT_EQ(unicode::find_text("CAFE\u0301!", "café"), (TextMatch{0, 6}));
    EXPECT_EQ(unicode::find_text("abc", ""), (TextMatch{0, 0}));
    EXPECT_EQ(unicode::find_text("", "a"), std::nullopt);
    // 🇫🇷🇵🇱の中央は、RとPが並ぶが、国旗の境目である。
    EXPECT_EQ(unicode::find_text("🇫🇷🇵🇱", "\U0001F1F7\U0001F1F5"), std::nullopt);
}
```

## 32.8 テストする

Unicodeは、公式のテストデータを配っています。正規化は約2万行、書記素クラスターは853行です。正規化では、データに現れない残りのコードポイントが、すべて**変わらない**ことも確かめるように決められています。

どちらも、すべて合格しました。

コードを12通りに壊すと、11通りがすぐに見つかりました。見つからなかったのは、`match_key`で、最初の`to_nfd`を消したものです。公式のデータは、正規化とケースフォールディングの**組み合わせ**までは試していません。

調べると、違いが出るのは、結合文字U+0345がある場合だけでした。この文字は、フォールディングをすると、結合文字ではない`ι`に変わります。先に並べ替えておかないと、同じはずの2つが違う結果になります。そのためのテストを加えました。

逆に、フォールディングの**後**にもう一度`to_nfd`を呼ぶ処理は、不要でした。1文字ずつの規則1,533個をすべて調べ、変換した後の文字が、さらに分けられることはないと確かめられたので、消しました。

## 32.9 計測する

条件は、これまでの章と同じです。Core i9-12900K、Windows 11、MSVC 14.52、Release構成で9回計測し、中央値を載せます。かっこ内は変動係数です。詳細は[計測結果の説明](../bench/results/README.md)、元の数値は[32-unicode-text.json](../bench/results/32-unicode-text.json)にあります。

1 MiBのテキストに対する時間です。検索は、どれも見つからない言葉を最後まで探します。単位はミリ秒です。

<!-- bench: 32-unicode-text.json ms unicode/{r}/{c} find_bytes,nfc,nfc_then_find,graphemes,find_text english,japanese -->
| 処理 | 英文 | 日本語 |
|---|---|---|
| バイトのまま探す | 0.0797（1.5%） | 0.0896（1.1%） |
| NFCに直す | 37.2（1.0%） | 17.8（1.4%） |
| NFCに直してから探す | 37.2（2.1%） | 18.0（2.7%） |
| 書記素クラスターに分ける | 19.5（2.3%） | 8.48（1.3%） |
| 文字として探す | 57.2（2.6%） | 24.7（1.9%） |

**事実。**

- 文字として探すと、バイトのまま探すより、日本語で約280倍、英文で約700倍の時間がかかった
- NFCに直してから探す時間のほとんどは、NFCに直す時間だった
- バイトのまま探す場合を除いて、日本語より英文のほうが約2倍遅かった。同じ1 MiBでも、英文は1文字が1バイト、日本語はほとんどが3バイトなので、英文のほうがコードポイントの数がずっと多い

英文はすべてASCIIなので、NFCに直しても何も変わりません。それでも37ミリ秒かかりました。ASCIIだけの部分を飛ばす工夫（練習問題4）には、大きな効果があるはずです。

時間の多くは、文字ごとに何度も二分探索をすることと、メモリーの確保に使われていると考えられます（推測。内訳は計測していません）。

## 32.10 いつ使うのか

すべての処理で、いつも文字として比べる必要はありません。次のように使い分けます。

- **入口で一度だけNFCに直し、後はバイトのまま探す。** 自分で保存するデータなら、これが基本になる。大量に探しても、直す手間は1回で済む
- **検索用に、`match_key`の形を別に保存する。** 大文字と小文字も区別しない検索を、何度も行う場合
- **文字として探す。** 直していないテキストを1回だけ探し、元の位置が必要な場合
- **書記素クラスターに分ける。** カーソルの移動、文字数の表示、途中で切って`…`を付ける処理

**使ってはいけない場面**もあります。

- **ファイル名やパスワードを、勝手に正規化しない。** Windowsのファイル名は、`が`の2つの表し方を区別する。直すと、開けなくなることがある
- **並べ替えの順序に使わない。** 言語ごとの辞書の順序には、別の規格がある
- **単語の区切りに使わない。** 日本語の単語の区切りには、辞書を使う方法などが必要になる［3］

C++の標準ライブラリには、これらの機能がありません。本番では、ICUライブラリを使います。Windows 10からは、OSにも含まれています［4］。

## まとめ

- 「同じ」には段階がある。目的で選ぶ
- NFDは分けて並べ替え、NFCはその後でまとめる。どちらも、表し方の違いだけをなくす
- 書記素クラスターは、利用者が見る1文字に近い。規則は、直前の文字だけでは決まらない
- 入口で正規化しておけば、これまでのバイト単位の検索が、そのまま使える

第7部は、これで終わりです。第8部では、これまでの部品を組み合わせて、文字列を探すコマンド`minigrep`を作ります。

## 練習問題

1. **（手で追う）** `か`、濁点（U+3099）、`は`、半濁点（U+309A）、`A`という5つのコードポイントを、NFCに直してください。書記素クラスターはいくつでしょうか。
2. **（考える）** 国旗の絵文字が並んだ`🇫🇷🇵🇱`から、バイトのまま`🇷🇵`に当たる2文字を探すと、見つかります。なぜでしょうか。
3. **（コードを変える）** 先頭から`n`個の「見た目の文字」を返す関数と、見た目の文字の順序を逆にする関数を書いてください。
4. **（コードを変えて計測する）** `to_nfc`に、すべてがASCIIなら、そのまま返す近道を加えてください。32.9節の英文の時間は、どれだけ短くなるでしょうか。

解答例は[巻末](answers.md#第32章-正規化大文字小文字書記素クラスター)にあります。

## 参考文献

1. The Unicode Consortium. "Unicode Standard Annex #15: Unicode Normalization Forms". <https://www.unicode.org/reports/tr15/>
2. The Unicode Consortium. "CaseFolding.txt", Unicode Character Database 18.0.0. <https://www.unicode.org/Public/18.0.0/ucd/CaseFolding.txt>
3. The Unicode Consortium. "Unicode Standard Annex #29: Unicode Text Segmentation". <https://www.unicode.org/reports/tr29/>
4. Microsoft Learn. "International Components for Unicode (ICU)". <https://learn.microsoft.com/windows/win32/intl/international-components-for-unicode--icu->
