# 第4章 C++の文字列の中身

文章に、それぞれの文字がいくつあるかを数えます。256個の箱を用意し、文字の値を箱の番号にするのが簡単です。

`tests/byte_test.cpp`

<!-- file: tests/byte_test.cpp -->
```cpp
// 間違い：charをそのまま添字に使っている。
int count_a_without_conversion(std::string_view text) {
    std::array<int, 256> counts{};
    for (const char c : text) {
        ++counts[c];
    }
    return counts['a'];
}
```

`"banana"`では、正しく3を返します。`"あ"`を渡すと、Debug構成では次のメッセージを出して止まります。

```
Assertion failed: array subscript out of range
```

ところが、Release構成では何事もなく0を返しました。`"あ"`に`a`はないので、答えは合っています。しかし内部では、配列の外を書き換えています。`/W4`の警告も出ませんでした。

原因は、`char`を「文字」だと思っていることにあります。この章の中心になる考え方は、**文字列はバイトの列である**ということです。章を終えると、次のことができるようになります。

- 負の`char`によるバグを説明し、避けられる
- `std::string`がどこに文字を置くかを知り、`std::string_view`が無効になる場面を見分けられる
- バイト数と、人が数える文字数が違う理由を説明できる

## 4.1 `char`には負の値がある

**バイト（byte）**は8ビットの値で、256通りあります。`char`は1バイトの型です。256通りを、0から255と見ることも、-128から127と見ることもできます。

どちらになるかは、C++の規格では決められておらず、処理系に任されています［1］。MSVCでは、特別なオプションを付けない限り、-128から127です。英数字は127以下なので問題は起きません。日本語を表すバイトは、すべて0x80（128）以上なので、負になります。

`"aあ"`の4つのバイトを見てみましょう。

| バイト | ビット | `char`としての値 | 0から255としての値 |
|---|---|---:|---:|
| `61` | `0110 0001` | 97 | 97 |
| `E3` | `1110 0011` | -29 | 227 |
| `81` | `1000 0001` | -127 | 129 |
| `82` | `1000 0010` | -126 | 130 |

負の値は、最も左のビットが1のときに現れます。0から255としての値から、256を引いた数です。

`counts[c]`では、`c`が-29になりました。`std::array`の添字は符号なし整数なので、-29は巨大な数に変わり、配列のはるか外を指します。

### `unsigned char`を経由する

直すには、いったん`unsigned char`に変換します。毎回書くと忘れるので、関数にします。

`include/stralgo/byte.hpp`

<!-- file: include/stralgo/byte.hpp -->
```cpp
// charを、配列の添字に使える0から255までの値に変換する。
constexpr std::size_t to_index(char c) {
    return static_cast<unsigned char>(c);
}
```

`static_cast<std::size_t>(c)`と直接書いてはいけません。負の値のまま変換され、巨大な数になります。

第8章のHorspool法や第14章のトライなど、文字で表を引くアルゴリズムでは、必ずこの関数を使います。

### 標準の関数でも同じことが起きる

`<cctype>`の`std::isalpha`や`std::tolower`も、同じ注意が必要です。引数は`int`ですが、渡せるのは0から255までの値と`EOF`だけです。それ以外の値を渡したときの動作は、決められていません［2］。

`std::isalpha`に`"あ"`のバイトをそのまま渡すと、Debug構成では`c >= -1 && c <= 255`という条件に反したと報告されました。Release構成では、何も言わずに0が返りました。

渡す前に、`static_cast<unsigned char>(c)`と変換してください。

### ASanがあれば十分か

第1章では、範囲外の読み取りをASanが見つけました。今回はどうでしょうか。

`std::array`の代わりに、昔ながらの配列`int counts[256]`で同じ間違いを書き、ASanを付けて動かしました。結果は、**検出されませんでした**。

ASanは、配列のすぐ外側に「立入禁止」の区画を置き、触れたら報告します。遠く離れた場所に飛び込み、そこが別の用途で使えるメモリーだと、区別できません。今回は、先頭から100バイト以上離れた場所を読み書きしていたため、区画を飛び越えたのだと考えられます。

`std::array`や`std::vector`を使えば、Debug構成が添字を1回ずつ検査します。この本で、昔ながらの配列を避けるのはこのためです。道具ごとに見つけられる間違いが違うので、`debug`と`asan`の両方でテストします。

## 4.2 `std::string`は、どこに文字を置くのか

`std::string`のオブジェクトの大きさは、文字列の長さによりません。このPCのRelease構成では、いつも32バイトです。では、1000文字の文字列は、どこにあるのでしょうか。

答えは、長さによって違います。MSVCの`std::string`には、15文字までの文字列を**オブジェクト自身の中**に置く工夫があります。

```
短い文字列（15文字まで）
  ┌─────────────────────────┬──────┬──────┐
  │ h e l l o \0            │ 長さ │ 容量 │
  └─────────────────────────┴──────┴──────┘
    16バイト                   8      8

長い文字列（16文字から）
  ┌─────────────────────────┬──────┬──────┐
  │ 文字の置き場所を指す    │ 長さ │ 容量 │
  └────────────┬────────────┴──────┴──────┘
               ↓
             ヒープ  T h e  l i b r a r y ...
```

この工夫を**SSO（small string optimization、短い文字列の最適化）**と呼びます。**ヒープ（heap）**は、実行中に必要な大きさを借りるメモリー領域です。借りる手続きには時間がかかるので、短い文字列では省いています。

15という境目は、MSVCのものです。ほかの処理系では違うので、この値に頼ったコードは書かないでください。

テストで確かめます。文字の置き場所が、オブジェクトの範囲の中にあるかを調べます。

`tests/string_memory_test.cpp`

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringMemory, ShortStringIsStoredInside) {
    EXPECT_TRUE(stored_inside(std::string(15, 'x')));
    EXPECT_FALSE(stored_inside(std::string(16, 'x')));
}
```

### 1文字の差を測る

15文字と16文字で、作る時間は変わるでしょうか。既にある文字列から`std::string`を作り、捨てるまでの時間を測りました。比較のため、次の節で説明する`std::string_view`も並べます。

15文字までは一定で、16文字でヒープの分だけ遅くなる、と予想しました。単位はナノ秒です。

<!-- bench: 04-strings.json ns make/{c}/{r} 1,8,15,16,32,1024 string,string_view -->
| 文字数 | `std::string` | `std::string_view` |
|---|---|---|
| 1 | 4.68（1.1%） | 1.73（1.8%） |
| 8 | 4.68（1.3%） | 1.75（2.4%） |
| 15 | 4.67（1.1%） | 1.74（1.1%） |
| 16 | 24.5（1.0%） | 1.74（1.4%） |
| 32 | 26.6（1.1%） | 1.74（2.6%） |
| 1024 | 34.9（1.4%） | 1.75（2.0%） |

予想どおり、16文字で5倍ほどに跳ね上がりました。1024文字でも16文字の1.5倍ほどなので、この範囲では、文字のコピーよりも、ヒープを借りて返す手続きのほうが重いことになります。

条件は[計測結果の説明](../bench/results/README.md)、元の数値は[04-strings.json](../bench/results/04-strings.json)にあります。

## 4.3 `std::string_view`は、持ち主ではない

`std::string_view`は、「どこから」「何文字」の2つだけを覚えます。文字をコピーしないので、長さが1024文字でも、作る時間は変わりませんでした。

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringMemory, ViewSharesCharacters) {
    const std::string text = "hello world";
    const std::string_view word = std::string_view(text).substr(6);
    EXPECT_EQ(word, "world");
    EXPECT_EQ(word.data(), text.data() + 6);
}
```

`std::string`の`substr`は新しい文字列を作りますが、`std::string_view`の`substr`は、見る範囲を変えるだけです。検索のように部分文字列を何度も調べる処理で、大きな差になります。

この本の検索関数は、テキストとパターンを`std::string_view`で受け取ります。`std::string`も文字列リテラルも、コピーせずに渡せるからです。

### 寿命が切れる

持ち主ではないので、元の文字列が消えると、`std::string_view`は消えたメモリーを指したままになります。

<!-- file: tests/string_memory_test.cpp -->
```cpp
    const auto first_char_after_death = [](std::size_t size) {
        std::string_view view;
        {
            const std::string text(size, 'x');
            view = text;
        }
        const volatile char c = view[0];
        return c;
    };
    EXPECT_DEATH(first_char_after_death(16), "heap-use-after-free");
    EXPECT_DEATH(first_char_after_death(15), "stack-use-after-scope");
```

内側の波かっこを抜けると`text`は消え、`view`だけが残ります。ASanは、2つの場合に違う名前を付けました。

- 16文字：ヒープに返した後のメモリーを使った（heap-use-after-free）
- 15文字：もう使えなくなった変数の中を見た（stack-use-after-scope）

4.2節で見た、文字の置き場所の違いが、そのまま現れています。

ASanなしで、寿命の切れた`std::string_view`を表示してみました。

| 構成 | 16文字の`x` | 15文字の`x` |
|---|---|---|
| Debug | 文字化け | 何も見えない |
| Release | **正しく表示された** | 何も見えない |

いちばん怖いのは、正しく表示された場合です。返したメモリーに、たまたま前の内容が残っていただけです。別の処理が同じ場所を使えば、いつ壊れてもおかしくありません。

### 避けるための約束

| 使う場所 | `std::string_view`でよいか |
|---|---|
| 関数の引数 | よい。呼び出しが終わるまで、元の文字列は残っている |
| 関数の戻り値 | 引数で受け取った文字列の一部なら、注意して使える。関数の中で作った文字列はだめ |
| クラスのメンバー | 避ける。元の文字列のほうが長く残ると保証できる場合だけ使う |

この本では、前処理済みの検索器がパターンを`std::string`で持ちます。上の3行目に当たるからです。

もう1つ、見落としやすい場面があります。短い`std::string`を**ムーブ**したときです。

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringMemory, MoveKeepsAddressOnlyForLongString) {
    std::string long_string(16, 'x');
    const char* const long_address = long_string.data();
    const std::string moved_long = std::move(long_string);
    EXPECT_EQ(moved_long.data(), long_address);

    std::string short_string(15, 'x');
    const char* const short_address = short_string.data();
    const std::string moved_short = std::move(short_string);
    EXPECT_NE(moved_short.data(), short_address);
}
```

長い文字列では、置き場所の情報だけが移り、文字は動きません。短い文字列では、文字がオブジェクトの中にあるので、新しいオブジェクトへ移されます。元の場所を指していた`std::string_view`は、無効になります。

たとえば`std::vector<std::string>`に要素を加えると、要素が別の場所へムーブされることがあります。「長い文字列で試したら動いた」では、安全だと言えません。

### 終わりの目印がない

`std::string`の文字の後ろには、必ず`'\0'`があります。`std::string_view`には、その保証がありません。文字列の途中までを指しているかもしれないからです。

`'\0'`を終わりの目印とするC言語の関数に、`view.data()`だけを渡してはいけません。範囲を越えて読み続けるおそれがあります。

## 4.4 バイトと文字

「文字」という言葉は、少なくとも3つの違うものを指します。

| 数えるもの | 説明 | `が`の場合 |
|---|---|---|
| バイト | メモリーの単位 | 3個または6個 |
| **コードポイント（code point）** | Unicodeが割り当てた番号 | 1個または2個 |
| 人が見る1文字 | 画面での1つのまとまり | 1個 |

この本のソースコードは、文字列を**UTF-8**で表します。UTF-8は、1つのコードポイントを1から4バイトで表す方法です。

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringBytes, SizeCountsBytes) {
    EXPECT_EQ("a"sv.size(), 1u);
    EXPECT_EQ("é"sv.size(), 2u);
    EXPECT_EQ("あ"sv.size(), 3u);
    EXPECT_EQ("😀"sv.size(), 4u);
}
```

`size()`が返すのは、いつもバイト数です。`substr`で途中を切ると、1文字の途中で切れることもあります。

### 同じに見えて、違う文字列

`が`には、2通りの表し方があります。1つのコードポイントで表す方法と、`か`に結合用の濁点を続ける方法です。画面では、ほとんど区別できません。

<!-- file: tests/string_memory_test.cpp -->
```cpp
    EXPECT_NE(composed, decomposed);
    EXPECT_EQ(composed.size(), 3u);
    EXPECT_EQ(decomposed.size(), 6u);
    EXPECT_EQ(naive::find_all(composed, "か"), (std::vector<std::size_t>{}));
    EXPECT_EQ(naive::find_all(decomposed, "か"), (std::vector<std::size_t>{0}));
```

`composed`が前者、`decomposed`が後者です。バイトが違うので等しくなく、`か`を探した結果も違います。どちらかにそろえる**正規化**は、第32章で扱います。

### それでも、バイトのまま検索してよい

日本語を検索するのに、バイトの列として探して大丈夫でしょうか。文字の途中に、誤って一致する心配があります。

この心配は、文字の表し方によっては現実になります。以前から使われてきたShift_JISでは、`表`の2バイト目が、`\`と同じ値0x5Cです。バイトのまま`\`を探すと、`表`の中に見つかってしまいます。

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringBytes, ShiftJisCanMatchInsideCharacter) {
    // Shift_JISの「表」は、2バイト目が'\\'と同じ値になる。
    EXPECT_EQ(naive::find_all("\x95\x5c"sv, "\\"), (std::vector<std::size_t>{1}));
    EXPECT_EQ(naive::find_all("表"sv, "\\"), (std::vector<std::size_t>{}));
}
```

UTF-8では起きません。文字の**先頭**に使うバイトと、**2バイト目以降**に使うバイトの範囲が、重ならないように作られているからです［3］。

- 2バイト目以降は、必ず0x80から0xBFまでの値
- 先頭のバイトは、必ずそれ以外の値

パターンの先頭が文字の先頭のバイトなら、テキストの2バイト目以降とは決して一致しません。だから、正しいUTF-8のテキストから、正しいUTF-8のパターンを探すなら、一致は必ず文字の先頭から始まります。

これが、この本の検索をすべてバイト単位で書く理由です。検索の部分は、文字の仕組みを知らなくても正しく動きます。

### 並べ替えの順序

`std::string`や`std::string_view`を`<`で比べると、バイトを0から255の値として比べます［4］。4.1節の`char`どうしの比較とは、結果が変わります。

<!-- file: tests/string_memory_test.cpp -->
```cpp
TEST(StringBytes, ComparisonTreatsBytesAsUnsigned) {
    EXPECT_LT(std::string_view("z"), std::string_view("あ"));
    EXPECT_GT('z', "あ"[0]);
}
```

1行目は「`z`は`あ`より小さい」、2行目は「`z`は`あ`の先頭の`char`より大きい」です。自分で文字を1つずつ比べるときは、`to_index`を通せば標準ライブラリと同じ順になります。第17章の文字列のソートで必要になります。

## 4.5 使い分けの目安

| やりたいこと | 使うもの |
|---|---|
| 文字列を保管する、書き換える | `std::string` |
| 呼び出しの間だけ読む | `std::string_view` |
| 文字で表を引く | `to_index`で変換した値と、`std::array` |
| 部分文字列を探す | バイトのまま検索する |
| 文字数を数える、1文字ずつ区切る、大文字と小文字をそろえる | バイト単位の処理は使わない（第31章、第32章） |

表の最後の行は、特に注意してください。`std::tolower`で日本語や`é`を正しく扱うことはできません。バイト単位で済む処理と、文字の知識が必要な処理を分けて考えることが大切です。

## まとめ

- `char`は負になりうる。添字や`<cctype>`の関数には、`unsigned char`を経由して渡す
- MSVCの`std::string`は、15文字まではオブジェクトの中、16文字からはヒープに文字を置く
- `std::string_view`は持ち主ではない。元の文字列より長く使ってはいけない
- 正しく見えることは、正しい証拠にならない。Releaseでは、壊れたコードが期待どおりの表示をした
- UTF-8なら、バイトのまま検索しても文字の途中には一致しない

第1部はここまでです。ビルド、テスト、計測、そして文字列の中身という土台がそろいました。次の第5章からは、いよいよ検索アルゴリズムに入ります。最初の相手は、第2章で作った素朴な検索です。

## 練習問題

1. **（手で追う）** `"é"`のUTF-8は、`C3 A9`の2バイトです。それぞれを`char`として見た値と、0から255として見た値を求めてください。
2. **（手で追う）** MSVCの`std::string`がヒープを使わずに置けるのは、`あ`なら何文字まででしょうか。`😀`ではどうでしょうか。
3. **（コードを変える）** 正しいUTF-8の文字列を受け取り、コードポイントの数を返す関数を書いてください。4.4節の、2バイト目以降の値の範囲を手がかりにします。
4. **（コードを変える）** 次の関数は、前後の空白を除いた結果を返します。何が問題でしょうか。どう直せばよいでしょうか。

   ```cpp
   std::string_view trim(std::string text);
   ```

5. **（計測して考える）** 4.2節の計測を、`x`の代わりに`あ`を5文字、6文字並べた文字列で行うと、どうなるでしょうか。先に予想し、`bench/string_bench.cpp`を変えて確かめてください。

解答例は[巻末](answers.md#第4章-cの文字列の中身)にあります。

## 参考文献

1. C++ Working Draft, [basic.fundamental]. <https://eel.is/c++draft/basic.fundamental>
2. Microsoft Learn. "isalpha, iswalpha, _isalpha_l, _iswalpha_l". <https://learn.microsoft.com/cpp/c-runtime-library/reference/isalpha-iswalpha-isalpha-l-iswalpha-l>
3. F. Yergeau. "UTF-8, a transformation format of ISO 10646". RFC 3629, 2003. <https://www.rfc-editor.org/rfc/rfc3629>
4. C++ Working Draft, [char.traits.specializations.char]. <https://eel.is/c++draft/char.traits.specializations.char>
