# 第10章 quickfixとgrep

> **この章のねらい**：プロジェクト全体を検索した結果やコンパイルエラーを「場所の一覧」として扱う quickfix の仕組みを理解し、一覧を順にたどって直したり、一覧のすべての場所にまとめてコマンドを実行したりできるようになります。

Visual Studio では、「フォルダーを指定して検索」の結果や、ビルドの「エラー一覧」をダブルクリックして、該当する場所へ飛びます。Neovim でこれに当たるのが **quickfix** です。quickfix は「ファイル名、行、列、説明文」の組を並べた一覧で、検索結果、コンパイラーのエラー、後の章で扱う clangd の診断や自作プラグインの結果など、さまざまなものを同じ形で扱えます。一覧の作り方が違っても、たどり方と使い方は同じです。一度覚えれば、ずっと使える仕組みです。

## 10.1 ripgrep を入れる

プロジェクト全体の検索には、外部の検索ツールを使います。本書では、高速な検索ツール **ripgrep**（コマンド名は `rg`）を使います。ripgrep は後の章のファジーファインダー（第22章）でも使うので、ここで入れておきましょう。

```powershell
winget install BurntSushi.ripgrep.MSVC
```

インストールしたら、新しいターミナルを開いて `rg --version` を実行し、バージョンが表示されることを確かめます。

Neovim は起動時に `rg` が使えるかどうかを調べ、使える場合は `:grep` コマンドで ripgrep を使うように設定します。ripgrep を入れたあとで Neovim を起動し直し、次のコマンドで確かめてください。

```vim
:set grepprg?
```

`grepprg=rg --vimgrep -uu ` と表示されれば準備完了です。`findstr /n $* nul` と表示された場合は、Neovim が `rg` を見つけられていません。`PATH` が通った新しいターミナルから Neovim を起動し直してください。

`-uu` は、`.gitignore` の指定や隠しファイルも無視せずにすべてを検索する、という指定です。ビルドの出力フォルダーまで検索されて結果が多すぎると感じたら、第14章で `grepprg` を自分好みに設定し直します。

## 10.2 `:grep` で検索して一覧を作る

textkit のフォルダーで Neovim を起動し、次のコマンドを実行します。

```vim
:grep TODO
```

ripgrep が、現在のフォルダー以下のすべてのファイルから `TODO` を探します。結果は quickfix の一覧に入り、カーソルは最初に見つかった場所へ移動します。最初の場所へ移動したくないときは、`:grep!` のように `!` を付けます。

`:grep` の引数は、そのまま ripgrep に渡されます。そのため、パターンは Neovim の正規表現ではなく、ripgrep の正規表現で書きます。よく使う指定を挙げます。

| 例 | 意味 |
|---|---|
| `:grep -w total` | 単語全体が `total` に一致する箇所（Neovim の `\<total\>` に当たる） |
| `:grep -i todo` | 大文字と小文字を区別しない |
| `:grep "std::string_view text"` | 空白を含むパターンは `"` で囲む |
| `:grep classify src` | `src` フォルダーの中だけを探す |
| `:grep -g "*.h" pragma` | ファイル名が `*.h` に一致するファイルだけを探す |

カーソルの下の単語を検索したいときは、`:grep -w ` まで入力してから `<C-r><C-w>` を押すと、単語がコマンドラインに入ります（第9章）。

## 10.3 一覧をたどる

quickfix の一覧は、次のキーやコマンドでたどります。

| キー / コマンド | 動作 |
|---|---|
| `]q` / `:cnext` | 次の場所へ |
| `[q` / `:cprev` | 前の場所へ |
| `[Q` / `:cfirst` | 最初の場所へ |
| `]Q` / `:clast` | 最後の場所へ |
| `:cc 3` | 3 番目の場所へ |
| `:copen` | 一覧をウィンドウで開く |
| `:cclose` | 一覧のウィンドウを閉じる |
| `:cwindow` | 一覧に場所があればウィンドウを開き、なければ閉じる |

`]q` と `[q` は Neovim の既定のキーマップです。第5章で学んだバッファの `]b` / `[b` と同じ形なので覚えやすいでしょう。

### quickfix ウィンドウ

`:copen` を実行すると、画面の下に **quickfix ウィンドウ**が開きます。1 行が一覧の 1 項目で、ファイル名、行番号、列番号、その行の内容が並んでいます。

```text
src\string_utils.cpp|71 col 8| // TODO: ASCII 以外の文字（全角英字など）は考慮していない
src\word_counter.cpp|16 col 12| // TODO: 句読点（, . ! ?）を取り除いてから数える
```

（行番号は、これまでの章でファイルをどう編集したかによって変わります。また、ripgrep は複数のファイルを並行して検索するので、項目の順序が入れ替わることもあります。）

quickfix ウィンドウの中では、`j` / `k` で項目を選び、`<CR>` を押すと、その場所が上のウィンドウに開きます。quickfix ウィンドウは開いたまま、上のウィンドウで編集を続けられます。ウィンドウの間は、第5章で学んだ `<C-w>j` / `<C-w>k` で行き来します。

## 10.4 ハンズオン：TODO を片付ける

textkit には、`TODO` コメントが 2 つあります。1 つは `word_counter.cpp` の「句読点を取り除いてから数える」で、もう 1 つは `string_utils.cpp` の「ASCII 以外の文字は考慮していない」です。前者を、第9章で作った `classify` を使って片付けます。

### 手順 1：TODO の場所へ移動する

1. `:grep TODO` を実行し、`:copen` で一覧を開きます。
2. quickfix ウィンドウで `word_counter.cpp` の行にカーソルを置き、`<CR>` を押します。上のウィンドウに `word_counter.cpp` が開き、カーソルが TODO の行に移ります。

### 手順 2：コードを直す

1. TODO の行で `dd` を押して、コメントを削除します。
2. `?const auto word<CR>` で、少し上にある `const auto word = trim(token);` の行に移動します。カーソルは `const` の先頭にあります。
3. `dw` を押して、`const ` を削除します。`auto word = trim(token);` になります。後で `word` の中身を変えるので、`const` を外しました。
4. `o` を押して、次の 6 行を入力し、`<Esc>` を押します。

   ```cpp
   while (!word.empty() && classify(word.front()) == char_class::punct) {
       word.remove_prefix(1);
   }
   while (!word.empty() && classify(word.back()) == char_class::punct) {
       word.remove_suffix(1);
   }
   ```

5. `classify` を使うので、ヘッダーを読み込みます。`gg` でファイルの先頭に戻り、`/string_utils.h<CR>` で `#include "textkit/string_utils.h"` の行に移動して、`O` を押し、`#include "textkit/char_class.h"` と入力して `<Esc>` を押します。
6. `:w` で保存します。

`add` 関数は次のようになりました。単語の前後にある句読点を取り除いてから数えるので、`world!` と `world` が同じ単語として数えられます。

```cpp
void word_counter::add(std::string_view text)
{
    for (const auto& token : split(text, ' ')) {
        auto word = trim(token);
        while (!word.empty() && classify(word.front()) == char_class::punct) {
            word.remove_prefix(1);
        }
        while (!word.empty() && classify(word.back()) == char_class::punct) {
            word.remove_suffix(1);
        }
        if (word.empty()) {
            continue;
        }
        auto it = word_counts_.find(word);
```

### 手順 3：残りを確かめる

もう一度 `:grep TODO` を実行すると、一覧に残るのは `string_utils.cpp` の 1 件だけです。こちらは本書の範囲では対応しないので、このまま残しておきます。

このように、「`:grep` で一覧を作る → 1 件ずつ移動して直す → もう一度 `:grep` して残りを確かめる」という流れが、quickfix を使った作業の基本です。第23章では、`:grep` の代わりにビルドのエラーで同じ流れを回します。

## 10.5 `:cdo`：一覧のすべての場所でコマンドを実行する

`:cdo` は、quickfix の一覧の各項目に移動して、そこで Ex コマンドを実行します。ファイルをまたいだ一括置換に向いています。

第6章では、`counts_` を `word_counts_` に変えるために、ヘッダーとソースのそれぞれで `:%s` を実行しました。今度は、もう 1 つのメンバー変数 `total_` を `word_total_` に変えて、名前を揃えます。`:cdo` を使えば、関係するファイルをまとめて処理できます。

1. 対象を一覧にします。`-w` で単語全体に一致させるので、`subtotal_` のような別の名前の一部には一致しません。

   ```vim
   :grep -w total_
   ```

2. `:copen` で一覧を確かめます。`word_counter.h` の宣言と、`word_counter.cpp` の `add`、`total`、`remove`、`clear` の中の 4 か所、合わせて 5 件が並びます。
3. 一覧のすべての場所で置換します。

   ```vim
   :cdo s/\<total_\>/word_total_/
   ```

4. 変更したファイルをすべて保存します。

   ```vim
   :wa
   ```

`:cdo` に渡すコマンドは、一覧の項目の**行**で実行されます。`:s` に範囲を付けていないので、それぞれの行だけが置換の対象です。1 つの行に置き換えたい箇所が複数ある場合は、`g` フラグを付けます。

置換は複数のファイルにまたがりますが、取り消しはファイルごとです。うまくいかなかった場合は、それぞれのファイルで `u` を押して戻します。

> 似たコマンドに `:cfdo` があります。こちらは一覧に含まれる**ファイル**ごとに 1 回だけコマンドを実行します。`:cfdo %s/\<total_\>/word_total_/g | update` のように、ファイル全体への置換と保存を組み合わせて使います。`update` は、変更があるときだけ保存するコマンドです。

## 10.6 location list

quickfix の一覧は、Neovim 全体で 1 つです。これに対して、**location list** はウィンドウごとに持てる一覧です。使い方は quickfix とほとんど同じで、コマンドの `c` を `l` に変えるだけです。

| quickfix | location list |
|---|---|
| `:grep` | `:lgrep` |
| `:copen` / `:cclose` | `:lopen` / `:lclose` |
| `]q` / `[q` | `]l` / `[l` |
| `:cdo` | `:ldo` |

例えば、左のウィンドウでヘッダーを、右のウィンドウでソースを見ながら、それぞれのウィンドウで別の検索結果をたどりたいときに使います。第20章では、clangd が報告したエラーや警告を location list に入れて、ファイルの中の問題を順にたどる方法を紹介します。

## 10.7 一覧を扱うそのほかの道具

### `:vimgrep`

`:vimgrep` は、外部ツールを使わずに Neovim 自身がファイルを検索するコマンドです。

```vim
:vimgrep /\<classify\>/ src/** include/**
```

パターンには Neovim の正規表現を使い、`/` で囲みます。`**` は「このフォルダー以下のすべて」を表します。ファイルを 1 つずつ Neovim に読み込んで調べるので ripgrep よりずっと遅いですが、ripgrep が入っていない環境でも使えるのと、第6章で学んだ正規表現をそのまま使えるのが利点です。

### 一覧の履歴

`:grep` を実行するたびに新しい一覧が作られますが、古い一覧も残っています。いくつ残すかは `chistory` オプションで決まり、既定では 10 個です。

| コマンド | 動作 |
|---|---|
| `:chistory` | 一覧の履歴を表示する |
| `:colder` | 1 つ前の一覧に戻る |
| `:cnewer` | 1 つ後の一覧に進む |

### 一覧を絞り込む

項目が多すぎるときは、Neovim に付属する cfilter プラグインで一覧を絞り込めます。プラグインは既定では読み込まれていないので、`:packadd` で読み込んでから使います。

```vim
:packadd cfilter
:Cfilter /word_counter/
```

`:Cfilter /{パターン}/` は、パターンに一致する項目だけを残した新しい一覧を作ります。`:Cfilter! /{パターン}/` は、逆に一致する項目を取り除きます。元の一覧には `:colder` で戻れます。

## 10.8 `:make`：ビルドのエラーを一覧にする

quickfix の名前は、もともと「コンパイラーのエラーを直して、すぐにまたコンパイルする（quick fix）」作業から来ています。`:make` コマンドは、`makeprg` オプションに設定したビルドコマンドを実行し、その出力からエラーの場所を読み取って quickfix の一覧を作ります。

```vim
:set makeprg?
```

既定値は `make` です。CMake と Ninja でビルドする textkit では、例えば次のように設定します。

```vim
:set makeprg=cmake\ --build\ build
```

ただし、コンパイラーの出力からファイル名や行番号を正しく読み取るには、`errorformat` オプションで出力の形式を教える必要があります。MSVC と clang では出力の形式が違うので、その設定も含めて、ビルドの環境を整える第23章で詳しく扱います。この章では、「ビルドエラーも `:grep` の結果と同じ一覧になり、`]q` でたどれる」ということだけ覚えておいてください。

## まとめ

- quickfix は「ファイル名、行、列、説明文」を並べた一覧です。検索結果もビルドエラーも同じ形で扱えます。
- ripgrep を入れると、`:grep` が ripgrep を使います。パターンは ripgrep の正規表現で書きます。
- 一覧は `]q` / `[q` でたどり、`:copen` でウィンドウに表示します。
- `:cdo` で一覧のすべての場所に Ex コマンドを実行できます。ファイルをまたいだ置換に便利です。保存は `:wa` で行います。
- location list はウィンドウごとの一覧で、コマンドの `c` を `l` に変えて使います。
- `:vimgrep` は Neovim の正規表現でファイルを検索します。`:colder` で前の一覧に戻り、`:Cfilter` で一覧を絞り込めます。
- `:make` はビルドのエラーを quickfix の一覧にします。設定は第23章で行います。

次の章では、大きな C++ のコードを読み進めるための移動の技を学びます。

## 練習問題

1. textkit の中で `std::string_view` という文字列が現れる場所を一覧にし、3 番目の場所に移動するには、どうしますか。
2. quickfix ウィンドウで項目を選んで開いたあと、quickfix ウィンドウに戻るには、どのキーを使いますか。
3. `:grep -w trim` の結果のうち、ヘッダー（`.h`）の項目だけを残すには、どうしますか。
4. `:cdo` と `:cfdo` の違いを説明してください。
5. `:grep` を実行したら、前に作った一覧が消えてしまいました。前の一覧に戻るにはどうしますか。

（答えの例：1. `:grep "std::string_view"` のあと `:cc 3`／2. `<C-w>j`（quickfix ウィンドウが下にある場合）。`:copen` でも quickfix ウィンドウに移れる／3. `:packadd cfilter` を実行してから `:Cfilter /\.h$/`（パターンはファイル名と行の内容の両方に照らし合わされる）。または、最初から `:grep -w -g "*.h" trim` で検索する／4. `:cdo` は一覧の項目（行）ごとに、`:cfdo` は一覧に含まれるファイルごとにコマンドを実行する／5. `:colder`）

## 参照した情報源

- `:help quickfix`、`:help location-list`（quickfix と location list）
- `:help :grep`、`:help 'grepprg'`、`:help 'grepformat'`（外部ツールによる検索）
- `:help :cnext`、`:help ]q`、`:help [q`、`:help [Q`、`:help ]Q`、`:help :cc`（一覧のたどり方）
- `:help quickfix-window`、`:help :copen`、`:help :cwindow`（quickfix ウィンドウ）
- `:help :cdo`、`:help :cfdo`、`:help :ldo`、`:help :update`（一覧に対するコマンドの実行）
- `:help :vimgrep`、`:help starstar-wildcard`（Neovim 自身による検索）
- `:help :colder`、`:help :chistory`、`:help 'chistory'`、`:help cfilter-plugin`（一覧の履歴と絞り込み）
- `:help :make`、`:help 'makeprg'`、`:help 'errorformat'`（ビルドとエラーの一覧）
- ripgrep の README（Windows でのインストール方法）、`rg --help`（ripgrep のオプション）
