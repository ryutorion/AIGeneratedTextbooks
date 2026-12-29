# 第1章 開発環境を作り、最初のテストを通す

「自分のPCでは動くのに、別のPCではビルドできない」。プログラムを書く人なら、一度は出会う問題です。

この本の準備中にも起きました。`"あ"`という文字列を含む小さなファイルは、執筆に使ったPCでは、設定なしで正しくビルドできました。ところが、日本語版のWindowsでよく使われる文字コードの設定に合わせると、同じファイルがエラーになります。

```
cs.cpp(1): warning C4819: The file contains a character that cannot be represented in the current code page (932). ...
cs.cpp(3): error C2001: newline in string literal
```

ソースコードは1文字も変えていません。違うのは、PCの設定だけです。

この本では、アルゴリズムの速さを測って比べます。ビルドの条件がPCごとに違っていたら、結果を比べることも、間違いを探すこともできません。そこで第1章では、**再現できるビルド（reproducible build）**を作ります。この本では、「同じファイルから始めれば、同じ道具と設定でビルドされること」という意味で使います。

章を終えると、次のことができるようになります。

- 必要な道具のバージョンを確かめられる
- コンパイラー、ライブラリ、オプションが、どのファイルで決まるか説明できる
- 「C++23でビルドされている」ことを、思い込みではなくテストとログで確かめられる

## 1.1 何を固定するのか

ビルドの結果は、ソースコードのほかに、次のものにも左右されます。

| 左右するもの | 違うと起きること | 決める場所 |
|---|---|---|
| コンパイラーの版 | 使える機能や最適化が変わる | Visual Studioのインストール（自分で確かめる） |
| C++の規格 | 書けるコードが変わる | `CMakeLists.txt` |
| コンパイルオプション | 警告や文字コードの扱いが変わる | `CMakeLists.txt` |
| ライブラリの版 | 動作や計測方法が変わる | `vcpkg.json` |
| ビルド構成 | 速さやエラー検査が変わる | `CMakePresets.json` |

コンパイラー以外は、すべてファイルに書けます。ファイルに書けば、Gitで記録し、他の人に渡せます。画面のボタンで設定した内容は、そのPCにしか残りません。

## 1.2 道具を確かめる

Visual Studio 2026のバージョン18.12以降を使います。`/std:c++23`というオプションは、同じ時期に公開されたMSVC Build Tools 14.52から、正式に使えるようになりました［1］。

Visual Studio Installerの「変更」を開き、「C++によるデスクトップ開発」のほかに、次の部品が選ばれているか確かめてください。

| 部品のID | 用途 |
|---|---|
| `Microsoft.VisualStudio.Component.VC.Tools.x86.x64` | コンパイラー本体 |
| `Microsoft.VisualStudio.Component.VC.CMake.Project` | CMakeとNinja |
| `Microsoft.VisualStudio.Component.Vcpkg` | ライブラリの導入 |
| `Microsoft.VisualStudio.Component.VC.ASAN` | メモリーの誤りの検出 |

それぞれの役割は次のとおりです。**CMake**は、ビルドの手順を作る道具です。**Ninja**は、その手順に従ってコンパイラーを呼び出します。**vcpkg**は、C++のライブラリを取得してビルドします。

次に、PowerShellでこの本のフォルダーに移動し、開発用のシェルに切り替えます。

```powershell
. .\scripts\dev-shell.ps1
```

先頭の`.`と空白は省略できません。付けないと、スクリプトが終わったときに設定が消えてしまいます。

「スクリプトの実行が無効」と表示されたときは、次を実行してからやり直してください。変更されるのは、いま開いているPowerShellだけです。

```powershell
Set-ExecutionPolicy -Scope Process RemoteSigned
```

準備ができたら、コンパイラーの版を表示します。

```powershell
cl
```

執筆に使ったPCでは、1行目に次のように表示されました。

```
Microsoft (R) C/C++ Optimizing Compiler Version 19.52.37032 for x64
```

確かめるのは2か所です。

- **`19.52`以上であること。** Build Toolsの14.52には、コンパイラーの19.52が入っています。番号の数え方が違うだけです
- **末尾が`x64`であること。** `x86`なら、32ビット向けのシェルが開いています

## 1.3 ライブラリを固定する

テストにはGoogleTest、計測にはGoogle Benchmarkを使います。必要なライブラリは`vcpkg.json`に書きます。このファイルを**マニフェスト（manifest）**と呼びます。

`vcpkg.json`

<!-- file: vcpkg.json -->
```json
{
  "name": "stralgo",
  "version": "0.1.0",
  "builtin-baseline": "d4482280f57e6bd76281d62d2ae5ead9f0597e7b",
  "dependencies": [
    "benchmark",
    "gtest"
  ],
  "overrides": [
    { "name": "benchmark", "version": "1.10.0" },
    { "name": "gtest", "version": "1.18.0" }
  ]
}
```

- `dependencies`は、必要なライブラリの名前です
- `builtin-baseline`は、vcpkgのリポジトリのコミットです。その時点で登録されていた版が、各ライブラリの下限になります［2］
- `overrides`は、使う版をちょうど1つに決めます。ほかの条件より優先されます［2］

名前だけを書いて版を決めないと、いつ、どのvcpkgでビルドしたかによって、入る版が変わりかねません。実際、執筆時点の最新のリリースタグ（2026.10.16）を基準にすると、Google Benchmarkは1.10.0ではなく1.9.5になりました。

ライブラリは、このプロジェクト専用の場所に入ります。ほかのプロジェクトが別の版を使っていても、影響しません。

## 1.4 ビルドの条件を固定する

`CMakeLists.txt`は、何をどのようにビルドするかを書くファイルです。ここでは、この章で大切な部分だけを見ます。

`CMakeLists.txt`

<!-- file: CMakeLists.txt -->
```cmake
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    # Visual Studio同梱のCMake 4.3.1は、C++23の指定を/std:c++latestに変換する。
    # 将来の実験的な機能が混ざらないよう、/std:c++23に固定する。
    set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "-std:c++23")
    add_compile_options(/W4 /permissive- /utf-8)
    if(STRALGO_ASAN)
        add_compile_options(/fsanitize=address)
    endif()
endif()
```

最初の3行でC++23を求めます。それなのに、なぜ`-std:c++23`をもう一度書くのでしょうか。1.6節で、テストを使って理由を確かめます。

`add_compile_options`の3つは、すべてのファイルに付けます。

| オプション | 働き |
|---|---|
| `/W4` | 多くの警告を表示する。間違いに早く気づける |
| `/permissive-` | 規格に合わない書き方を、エラーとして扱う |
| `/utf-8` | ソースコードも、実行時の文字列も、UTF-8として扱う |

`/utf-8`を付けず、ファイルの先頭に目印（BOM）もないとき、コンパイラーは、ソースコードがWindowsに設定された文字コードで書かれていると考えます［3］。章の冒頭のエラーは、これが原因です。執筆に使ったPCは、たまたまWindowsの設定がUTF-8（番号は65001）だったので、問題が隠れていました。日本語版のWindowsでよく使われる設定は932です。

自分のPCで動くことは、設定が正しい証拠になりません。

## 1.5 ビルド構成に名前を付ける

同じコードを、目的に合わせて3通りにビルドします。その組み合わせに名前を付けたものが**プリセット（preset）**で、`CMakePresets.json`に書きます。

<!-- file: CMakePresets.json -->
```json
    {
      "name": "debug",
      "displayName": "Debug (テスト)",
      "inherits": "base",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug" }
    },
    {
      "name": "asan",
      "displayName": "Debug + AddressSanitizer (テスト)",
      "inherits": "base",
      "cacheVariables": { "CMAKE_BUILD_TYPE": "Debug", "STRALGO_ASAN": "ON" }
    },
```

| プリセット | 特徴 | 使う場面 |
|---|---|---|
| `debug` | 最適化しない。デバッグしやすい | ふだんのテスト |
| `asan` | メモリーの誤りを検出する | コミット前のテスト |
| `release` | 最適化する | 計測（第3章から） |

`inherits`は、共通の設定`base`を引き継ぐという意味です。

3つの構成は、`out/debug`、`out/asan`、`out/release`という別々のフォルダーに作られます。だから、切り替えても混ざりません。`out`は、いつ消しても作り直せます。

## 1.6 最初のテストを書く

環境が正しいことを、人の目ではなくテストに確かめさせます。

**GoogleTest**では、`TEST`で1つのテストを作り、`EXPECT_EQ`で2つの値が等しいことを確かめます。

`tests/environment_test.cpp`

<!-- file: tests/environment_test.cpp -->
```cpp
TEST(Environment, UsesCpp23) {
    EXPECT_EQ(_MSVC_LANG, 202302L);
}

TEST(Environment, StringLiteralsAreUtf8) {
    EXPECT_EQ(std::string_view("あ"), std::string_view("\xe3\x81\x82"));
}
```

`_MSVC_LANG`は、MSVCがどの規格でコンパイルしているかを表す数値です。C++23なら202302になります。C++の標準には`__cplusplus`もありますが、MSVCでは特別なオプションを付けない限り、古い値199711のままです［4］。

2つ目のテストは、`"あ"`がUTF-8の3バイトになっているかを調べます。バイトと文字の関係は、第4章で説明します。

### C++23になるまでの3段階

`UsesCpp23`は、本当に役に立つのでしょうか。`CMakeLists.txt`の設定を外したところから、1つずつ加えて確かめました。

| 段階 | 実際のオプション | `_MSVC_LANG` | テスト |
|---|---|---:|---|
| 規格を何も指定しない | `-std:c++17` | 201703 | 失敗 |
| `CMAKE_CXX_STANDARD 23`を加える | `-std:c++latest` | 202400 | 失敗 |
| `-std:c++23`への固定も加える | `-std:c++23` | 202302 | 成功 |

最初の段階でC++17になったのは、GoogleTestがC++17を求めるからです。

注意したいのは2番目です。「C++23にしてください」と書いたのに、Visual Studio 18.13に同梱されたCMake 4.3.1は`c++latest`を選びました。`c++latest`は、次の規格に向けた機能や、実験的な機能も使えるようにする指定です［4］。このとき、テストは次のように知らせます。

```
environment_test.cpp(10): error: Expected equality of these values:
  202400L
    Which is: 202400
  202302L
    Which is: 202302

[  FAILED  ] Environment.UsesCpp23 (0 ms)
```

同じ`CMakeLists.txt`でも、CMake 4.5.0では最初から`-std:c++23`になりました。CMakeの版によって結果が変わるのです。このテストがなければ、違いに気づかないまま先へ進んでいたでしょう。

## 1.7 ビルドしてテストを通す

### コマンドで行う

1.2節のシェルで、次の3つを順に実行します。

ビルドの手順を作ります。初回はライブラリもビルドするので、時間がかかります。

```powershell
cmake --preset debug
```

ビルドします。

```powershell
cmake --build --preset debug
```

テストを実行します。`ctest`は、CMakeに付属するテスト実行ツールです。

```powershell
ctest --preset debug
```

最後に次のように表示されれば成功です。テストの数は、章が進むと増えます。

```
100% tests passed, 0 tests failed out of 32

The following tests did not run:
	  7 - Environment.AddressSanitizerDetectsOutOfBoundsRead (Skipped)
```

1件が実行されなかった理由は、1.9節で分かります。

### Visual Studioで行う

> この手順は公式資料［5］をもとにしています。資料の一部はVisual Studio 2019の画面で説明されており、バージョン18.13の画面ではまだ確認していません。

1. 「ファイル」→「開く」→「フォルダー」で、この本のフォルダーを開く
2. ツールバーの構成の一覧から、「Debug (テスト)」を選ぶ
3. 「ビルド」→「すべてビルド」を選ぶ
4. 「テスト」メニューから、CTestの実行を選ぶ

フォルダーに`CMakePresets.json`があれば、Visual Studioはそれを使います［5］。コマンドと画面が同じファイルを読むので、設定がずれません。

## 1.8 ログで確かめる

テストが調べたのは、`environment_test.cpp`という1つのファイルだけです。ほかのファイルも同じ条件かどうかは、ビルドのログで確かめます。

```powershell
cmake --build --preset debug --clean-first --verbose | Select-String '-std:\S+' -AllMatches | ForEach-Object { $_.Matches.Value } | Group-Object -NoElement
```

`--clean-first`で最初からビルドし直し、`--verbose`で実際のコマンドを表示します。その中から`-std:`で始まる部分を取り出し、種類ごとに数えています。`-std:c++23`の1種類だけなら成功です。

個々のコマンドには、`/W4`、`/permissive-`、`/utf-8`も並んでいます。

```
cl.exe ... /Ob0 /Od /RTC1 -std:c++23 -MDd -Zi /W4 /permissive- /utf-8 ... environment_test.cpp
```

MSVCのオプションは、先頭が`/`でも`-`でも同じ意味です。

## 1.9 メモリーの誤りを見つける仕組みを確かめる

文字列アルゴリズムで起きやすい間違いの1つが、範囲外の読み取りです。たとえば、長さ8の配列で、位置8を読んでしまいます。正しい位置は0から7までです。

困ったことに、範囲外を読んでも、プログラムは何事もなかったように動き続けることがあります。C++の規格では、このような操作を**未定義動作（undefined behavior）**と呼び、何が起きるかを決めていません。

**AddressSanitizer（ASan）**は、メモリーの読み書きを実行時に見張り、範囲外に触れた時点でプログラムを止めて報告します。次のテストは、わざと範囲外を読み、本当に止まるかを確かめます。

<!-- file: tests/environment_test.cpp -->
```cpp
TEST(Environment, AddressSanitizerDetectsOutOfBoundsRead) {
#ifdef __SANITIZE_ADDRESS__
    const auto data = std::make_unique<char[]>(8);
    const volatile std::size_t outside = 8;
    EXPECT_DEATH(static_cast<void>(static_cast<volatile char&>(data[outside])),
                 "heap-buffer-overflow");
#else
    GTEST_SKIP() << "asanプリセットでだけ確かめる";
#endif
}
```

- `EXPECT_DEATH`は、渡した処理がプログラムを異常終了させ、指定した文字列を含むメッセージを出すことを確かめます
- `__SANITIZE_ADDRESS__`は、ASanが有効なときだけ定義されます。無効なら`GTEST_SKIP`で飛ばします
- `volatile`は、読み取りが最適化で消えるのを防ぎます

`debug`では飛ばされたテストが、`asan`では実行されます。

```powershell
cmake --preset asan
```

```powershell
cmake --build --preset asan
```

```powershell
ctest --preset asan
```

### ASanがなければどうなるか

`#ifdef`の条件を外し、`debug`でも無理に実行してみました。

```
environment_test.cpp(22): error: Death test: static_cast<void>(static_cast<volatile char&>(data[outside]))
    Result: failed to die.
```

「止まらなかった」という失敗です。範囲外を読んだのに、Debug構成のプログラムは異常に気づかず、先へ進みました。

だからこの本では、すべてのテストを`debug`と`asan`の両方で動かします。ただし、ASanが見つけるのは、**実際に実行された**誤りだけです。誤りを引き起こす入力を用意することは、テストを書く人の仕事です。

## 1.10 どこまで再現できるのか

この章の仕組みで、ライブラリの版、規格、オプション、ビルド構成はそろいました。執筆時には、フォルダーを別の場所に複製し、1.7節の手順だけで同じ結果になることも確かめています。

一方で、そろわないものもあります。

- **コンパイラーの版。** プリセットは、インストールされているものの中から既定の版を使います。更新すると、生成される機械語や計測結果が変わることがあります
- **PCの性能。** CPUやメモリーが違えば、計測結果も違います

だから計測結果には、コンパイラーの版とCPUを必ず添えます。

小さな使い捨てのプログラムなら、ここまでの準備は要りません。`cl`でファイルを1つコンパイルすれば十分です。何か月も使うコード、ほかの人に渡すコード、数値を比べるコードなら、準備の手間は見合います。

## まとめ

- ビルドの条件は、画面ではなくファイルに書く
- 自分のPCで動くことは、設定が正しい証拠にならない
- 指定した内容と、実際に使われた内容は違うことがある。テストとログで確かめる
- ASanは、Debug構成が見逃す範囲外の読み取りを見つける

次の第2章では、GoogleTestで文字列処理をテストする方法を学びます。「何を試せば、バグが見つかるのか」が中心の問いです。

## 練習問題

1. **（手で追う）** `vcpkg.json`の`overrides`で、`gtest`の版だけを`1.17.0`に変えたとします。`builtin-baseline`の時点の版は1.18.0です。入るのはどちらでしょうか。理由も答えてください。
2. **（コードを変える）** `__cplusplus`が202302であることを確かめるテストを加えてください。そのままでは失敗します。成功させるには、`CMakeLists.txt`をどう変えればよいでしょうか。
3. **（コードを変える）** `AddressSanitizerDetectsOutOfBoundsRead`の`outside`を7に変えると、`asan`での結果はどうなるでしょうか。先に予想してから試してください。
4. **（計測して考える）** `out/debug`を消し、`cmake --preset debug`にかかる時間を`Measure-Command { cmake --preset debug }`で測ってください。初めて実行したときより短くなったなら、なぜでしょうか。

解答例は[巻末](answers.md#第1章-開発環境を作り最初のテストを通す)にあります。

## 参考文献

1. Microsoft C++ Team Blog. "MSVC Build Tools Version 14.52 Now Generally Available". 2026. <https://devblogs.microsoft.com/cppblog/msvc-build-tools-version-14-52-now-generally-available/>
2. Microsoft Learn. "Versioning reference" (vcpkg). <https://learn.microsoft.com/vcpkg/users/versioning>
3. Microsoft Learn. "/utf-8 (Set source and execution character sets to UTF-8)". <https://learn.microsoft.com/cpp/build/reference/utf-8-set-source-and-executable-character-sets-to-utf-8>
4. Microsoft Learn. "/std (Specify Language Standard Version)". <https://learn.microsoft.com/cpp/build/reference/std-specify-language-standard-version>
5. Microsoft Learn. "Configure and build with CMake Presets in Visual Studio". <https://learn.microsoft.com/cpp/build/cmake-presets-vs>
