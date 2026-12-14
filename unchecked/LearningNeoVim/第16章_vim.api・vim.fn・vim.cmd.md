# 第16章 vim.api・vim.fn・vim.cmd

> **この章のねらい**：Lua から Neovim を操作する 3 つの入り口、`vim.api`（Neovim の API）、`vim.fn`（Vimscript の関数）、`vim.cmd`（Ex コマンド）の違いと使い分けを身につけます。カーソルの下の識別子がバッファの中に何回出てくるかを数える小さな関数を作ります。

第14章と第15章で、`vim.api.nvim_create_autocmd()`、`vim.fn.expand()`、`vim.cmd.edit()` のように、`vim.` で始まるいろいろな関数を使ってきました。この章では、これらがどういう仕組みで分かれているのかを整理します。第5部で自分のプラグインを書くときに、どこを探せば欲しい機能が見つかるかが分かるようになります。

## 16.1 3 つの入り口

Lua から Neovim の機能を使う入り口は、大きく分けて 3 つあります。

| 入り口 | 中身 | 例 |
|---|---|---|
| `vim.api` | Neovim の API。C で書かれた Neovim 本体の機能を直接呼ぶ | `vim.api.nvim_buf_get_lines(0, 0, -1, false)` |
| `vim.fn` | Vimscript の関数（組み込み関数）を Lua から呼ぶ | `vim.fn.expand("%:p")`、`vim.fn.strchars("日本語")` |
| `vim.cmd` | Ex コマンドを実行する | `vim.cmd("vsplit")`、`vim.cmd.edit("main.cpp")` |

これに加えて、Lua で書かれた便利な関数が `vim.` の下にたくさんあります。第13章の `vim.split()` や `vim.trim()`、第14章の `vim.keymap.set()`、第15章の `vim.hl.hl_op()` や `vim.system()` がそうです。また、オプションは `vim.o` などで（第14章）、変数は 16.5 節の `vim.g` などで読み書きします。

C++ にたとえると、`vim.api` は Neovim 本体が公開している C の関数群、`vim.fn` は古くからある互換のためのライブラリ、`vim.cmd` は「コマンド行に文字列を渡して実行してもらう」窓口です。

どれを使っても同じことができる場面がよくあります。たとえば、カーソルを 1 行目に動かすには、次の 3 通りの書き方があります。

```lua
vim.api.nvim_win_set_cursor(0, { 1, 0 })   -- API
vim.fn.cursor(1, 1)                         -- Vimscript の関数
vim.cmd.normal({ "gg", bang = true })       -- Ex コマンドの :normal! gg
```

使い分けの目安は、この章の最後（16.6 節）でまとめます。まずは、それぞれの入り口を順に見ていきます。

## 16.2 vim.api：Neovim の API

### 名前の付け方

API の関数は、すべて `nvim_` で始まります。多くは `nvim_{対象}_{動作}` という形の名前です。対象の部分で、関数を大まかに探せます。

| 名前の形 | 対象 | 例 |
|---|---|---|
| `nvim_buf_...` | バッファ | `nvim_buf_get_lines()`、`nvim_buf_set_lines()`、`nvim_buf_line_count()`、`nvim_buf_get_name()` |
| `nvim_win_...` | ウィンドウ | `nvim_win_get_cursor()`、`nvim_win_set_cursor()`、`nvim_win_get_buf()` |
| `nvim_tabpage_...` | タブページ | `nvim_tabpage_list_wins()` |
| `nvim_...`（対象なし） | Neovim 全体 | `nvim_get_current_buf()`、`nvim_create_autocmd()`、`nvim_create_user_command()` |

動作の部分には、決まった動詞が使われます。`get`（取り出す）、`set`（設定する）、`create`（作る）、`del`（消す）、`exec`（実行する）などです。たとえば「バッファの行を取り出す」なら `nvim_buf_get_lines`、「ウィンドウのカーソル位置を設定する」なら `nvim_win_set_cursor` です。名前を予想して `:help` を引くと、たいてい見つかります。

### バッファとウィンドウの番号

`nvim_buf_...` と `nvim_win_...` の関数は、1 つ目の引数で対象のバッファやウィンドウを指定します。`0` を渡すと、今のバッファ、今のウィンドウという意味になります。この本の例でも、ほとんど `0` を使います。

### 試してみる

`:=`（第13章）を使うと、API を 1 つずつ試して、結果をすぐに見られます。textkit の `src/word_counter.cpp` を開いて、次を順に実行してください。

```
:= vim.api.nvim_buf_line_count(0)
:= vim.api.nvim_buf_get_lines(0, 0, 3, false)
:= vim.api.nvim_buf_get_name(0)
```

1 つ目は行数（72）、2 つ目は先頭の 3 行のテーブル、3 つ目はファイルのフルパスを返します。

```
{ '#include "textkit/word_counter.h"', "", "#include <algorithm>" }
```

### 行番号は 0 から数える

`nvim_buf_get_lines(0, 0, 3, false)` が先頭の 3 行を返したことに注意してください。API の行番号は、**0 から数えて、終わりは含まない**（C++ の半開区間 `[first, last)` と同じ）のが原則です。2 つ目の引数が始まりの行（0 は 1 行目）、3 つ目が終わりの行（この行は含まない）です。終わりに `-1` を渡すと、最後の行まで、という意味になります。4 つ目の `false` は、範囲がバッファの外にはみ出したときに、エラーにせず切り詰める、という指定です。

ところが、返ってきた Lua のテーブルは 1 から数えます（第13章）。この 2 つが組み合わさると、こうなります。

```lua
local lines = vim.api.nvim_buf_get_lines(0, 0, -1, false)  -- 全部の行
print(lines[1])  -- 1 行目。テーブルの添字は、そのまま行番号として使える
```

バッファ全体を取り出したときは、テーブルの添字がそのまま行番号になります。ここは覚えやすいところです。

困るのはカーソルの位置です。カーソルを扱う関数は「マークと同じ数え方」で、行は 1 から、列は 0 から数えます（列はバイト単位です）。Vimscript の関数は、行も列も 1 から数えます。

| 関数 | 行 | 列 |
|---|---|---|
| `nvim_buf_get_lines()`、`nvim_buf_set_lines()` | 0 から（終わりは含まない） | なし |
| `nvim_win_get_cursor()`、`nvim_win_set_cursor()` | 1 から | 0 から |
| `vim.fn.line(".")`、`vim.fn.col(".")` | 1 から | 1 から |

試してみましょう。カーソルを 13 行目の `auto word = trim(token);` の `word` の `w` に置いて、次を実行します。

```
:= vim.api.nvim_win_get_cursor(0)
:= { vim.fn.line("."), vim.fn.col(".") }
```

1 つ目は `{ 13, 13 }`、2 つ目は `{ 13, 14 }` になります。同じ位置なのに列の数字が 1 つずれています。C++ の配列の添字のずれと同じ種類の間違いがここで起きやすいので、関数のヘルプで数え方を確かめる癖を付けてください。`:help api-indexing` に、例外の一覧があります。

### バッファを書き換える

`nvim_buf_set_lines()` は、範囲の行を置き換えます。始まりと終わりを同じにすると、その位置に行を差し込みます。

```
:lua vim.api.nvim_buf_set_lines(0, 0, 0, false, { "// TODO: 見直す" })
```

1 行目の前に、コメントの行が 1 行差し込まれます。`u` で取り消せます。最後の引数は、差し込む行のテーブルです。

## 16.3 vim.fn：Vimscript の関数

Vimscript には、何百もの組み込み関数があります。`vim.fn.関数名(引数)` と書くと、それを Lua から呼べます。引数と戻り値は、自動で変換されます。Vimscript のリストと辞書は Lua のテーブルに、文字列と数値はそのまま Lua の文字列と数値になります。

`vim.fn` でしかできないこと、`vim.fn` のほうが手軽なことが、たくさんあります。よく使うものを挙げます。

| 関数 | 返すもの |
|---|---|
| `expand("%:p")` | 今のファイルのフルパス（第5章のファイル名の修飾子が使える） |
| `expand("<cword>")` | カーソルの下の単語（`*` で検索する単語と同じ） |
| `line(".")`、`line("$")` | カーソルのある行の番号、最後の行の番号 |
| `getline(".")` | カーソルのある行の文字列 |
| `strchars(文字列)` | 文字の数 |
| `strdisplaywidth(文字列)` | 画面に表示したときの幅 |
| `executable(名前)`、`filereadable(パス)`、`isdirectory(パス)` | 1（ある）か 0（無い） |

第13章で、Lua の `#` は文字列のバイト数を返す、と書きました。文字の数を数えるのが `strchars()` です。

```
:= #"日本語"
:= vim.fn.strchars("日本語")
:= vim.fn.strdisplaywidth("日本語")
```

順に `9`、`3`、`6` になります。日本語の文字は 1 文字が 3 バイトで、画面では半角 2 文字分の幅を取るからです。右端をそろえて表示したいときは、文字の数ではなく `strdisplaywidth()` を使います。

関数の一覧は `:help function-list` にあります。「文字列を扱う関数」「カーソルの位置を扱う関数」のように目的別に並んでいるので、名前を知らない関数を探すときに便利です。

### 気を付けること

第15章で書いたとおり、Vimscript の関数は、真偽を `1` と `0` で返します。Lua では `0` も真なので、`if vim.fn.filereadable(path) == 1 then` のように、必ず数と比べてください。

名前に `#` を含む関数（プラグインの関数によくある形です）は、`vim.fn.foo#bar()` とは書けません。Lua の名前に `#` は使えないからです。`vim.fn["foo#bar"]()` と書きます。

## 16.4 vim.cmd：Ex コマンド

`vim.cmd()` は、文字列を Ex コマンドとして実行します。`:` の後ろに打つものを、そのまま渡します。

```lua
vim.cmd("vsplit")
vim.cmd("silent keeppatterns %s/\\s\\+$//e")
vim.cmd([[silent keeppatterns %s/\s\+$//e]])   -- 長い文字列なら \ を重ねなくてよい
```

`vim.cmd.コマンド名(引数)` という書き方もあります。第15章の `vim.cmd.edit(header)` がこれです。

```lua
vim.cmd.edit("src/main.cpp")                 -- :edit src/main.cpp
vim.cmd.normal({ "gg", bang = true })        -- :normal! gg
vim.cmd.write({ "out.txt", bang = true })    -- :write! out.txt
```

文字列をつなげてコマンドを組み立てるより、この書き方のほうが安全です。ファイル名に空白や `%` のような特別な文字が入っていても、Neovim が正しく扱ってくれるからです。第15章の `:CppNewClass` で `vim.cmd.edit(header)` と書いたのは、このためです。

`vim.cmd()` には、複数行の Vimscript をまとめて渡すこともできます。ネットで見つけた Vimscript の設定を、とりあえず `init.lua` で使いたいときに便利です。

```lua
vim.cmd([[
  highlight link CppTodo Todo
]])
```

## 16.5 変数：vim.g、vim.b、vim.w、vim.v

Vimscript の変数は、`vim.` の下のテーブルで読み書きします。第14章の `vim.g.mapleader` がその例です。

| Lua | Vimscript | 範囲 |
|---|---|---|
| `vim.g.名前` | `g:名前` | グローバル |
| `vim.b.名前` | `b:名前` | 今のバッファ |
| `vim.w.名前` | `w:名前` | 今のウィンドウ |
| `vim.v.名前` | `v:名前` | Neovim が用意している変数（読み取り専用のものが多い） |

試しに、textkit のファイルで次を実行してください。

```
:= vim.b.editorconfig
:= vim.v.count
```

1 つ目は、そのバッファに適用された `.editorconfig` の設定が入ったテーブルです（第12章で見た EditorConfig の機能が、ここに記録しています）。2 つ目は、直前のノーマルモードのコマンドに付けた回数で、キーマップの中で `3<leader>xx` のような回数を受け取るときに使います。

## 16.6 使い分けの目安

3 つの入り口を、次のように使い分けます。

1. **API（`vim.api`）にあるものは API を使う。** 引数と戻り値の型がはっきりしていて、速く、ヘルプの説明も詳しいからです。バッファの行の読み書き、カーソルの位置、autocmd、ユーザーコマンド、キーマップの一覧などは、API を使います。
2. **API に無いものは `vim.fn` を使う。** ファイル名の修飾子（`expand()`）、カーソルの下の単語（`<cword>`）、文字の数や表示の幅（`strchars()`、`strdisplaywidth()`）などです。
3. **Ex コマンドでしかできないことは `vim.cmd` を使う。** `:normal!`、`:s` での置換、ウィンドウの分割、ファイルを開くことなどです。

16.1 節のカーソルを 1 行目に動かす例なら、API の `nvim_win_set_cursor(0, { 1, 0 })` を使います。`:normal! gg` は、`gg` に自分でキーマップを割り当てていると、`!` を付け忘れたときにその割り当てが動いてしまいます。キーを打つ操作を再現する方法は、思わぬ動きをしやすいので、最後の手段にしてください。

## 16.7 カーソルの下の識別子を数える

ここまでの道具を組み合わせて、小さな関数を作ります。カーソルの下の識別子が、今のバッファに何回、どの行に出てくるかを表示します。たとえば、メンバー変数の名前を変える前に、どこで使われているかをざっと確かめるのに使えます。

`init.lua` の最後に、次を足してください。

```lua
-- カーソルの下の識別子が、今のバッファに何回出てくるかを数える
local function count_word()
  local word = vim.fn.expand("<cword>")
  if not word:match("^[%a_][%w_]*$") then
    vim.notify("カーソルの下に識別子がありません", vim.log.levels.WARN)
    return
  end

  local found = {}
  local lines = vim.api.nvim_buf_get_lines(0, 0, -1, false)
  for lnum, line in ipairs(lines) do
    for ident in line:gmatch("[%a_][%w_]*") do
      if ident == word then
        table.insert(found, lnum)
      end
    end
  end

  vim.notify(string.format("%s: %d 回（%s 行目）", word, #found, table.concat(found, ", ")))
end

vim.api.nvim_create_user_command("CountWord", count_word, { desc = "カーソルの下の識別子を数える" })
vim.keymap.set("n", "<leader>cw", count_word, { desc = "カーソルの下の識別子を数える" })
```

上から読んでいきます。

- `vim.fn.expand("<cword>")` で、カーソルの下の単語を取り出します（`vim.fn`）。
- 取り出した単語が C++ の識別子の形をしているかを、Lua のパターンで確かめます。カーソルが `::` のような記号の上にあると、`<cword>` は記号を返すからです。
- `vim.api.nvim_buf_get_lines(0, 0, -1, false)` で、バッファの全部の行を取り出します（`vim.api`）。16.2 節のとおり、テーブルの添字がそのまま行番号です。
- 各行から `[%a_][%w_]*`（英字か `_` で始まり、英数字と `_` が続くもの）を順に取り出し、探している単語と同じなら、行番号を記録します。
- `table.concat()` で行番号をつなげて、`vim.notify()` で表示します。

識別子を 1 つずつ取り出して比べているのがポイントです。単純に文字列を探す `line:find(word)` にすると、`word` を探したときに `word_counter` や `word_counts_` の中の `word` まで数えてしまいます。

`:restart` して、`src/word_counter.cpp` の 29 行目の `word_total_` にカーソルを置き、`<leader>cw`（スペース、`c`、`w`）を押してください。

```
word_total_: 4 回（29, 41, 61, 69 行目）
```

次に、13 行目の `auto word = trim(token);` の `word` で押すと、`word: 14 回` と表示されます。`word_counter` などは数えていません。

確かめに、同じ位置で `*` を押してみてください。`*` は「単語として一致するもの」を検索するので、カーソルは次に出てくる `word` へ移り、コマンド行の右に `[2/14]`（全部で 14 個のうちの 2 番目）のような検索の件数が表示されます。数が一致しました。

この関数には、まだ足りないところがあります。文字列リテラルやコメントの中の単語も数えてしまいますし、1 行に 2 回出てくると、行番号が 2 回並びます。C++ の構文を理解して数えるには、第19章の Tree-sitter や、第20章の clangd（言語サーバー）の力を借ります。

## まとめ

- Lua から Neovim を操作する入り口は、`vim.api`（Neovim の API）、`vim.fn`（Vimscript の関数）、`vim.cmd`（Ex コマンド）の 3 つです。
- API の関数は `nvim_` で始まり、多くは `nvim_{対象}_{動作}` という名前です。バッファやウィンドウの番号に `0` を渡すと、今のバッファやウィンドウになります。
- API の行番号は 0 から数え、終わりを含みません。カーソルの位置は行が 1 から、列が 0 から、Vimscript の関数は行も列も 1 から数えます。迷ったら `:help api-indexing` とその関数のヘルプを確かめます。
- `vim.fn` は Vimscript の関数を呼びます。真偽は 1 と 0 で返るので、数と比べます。文字の数は `strchars()`、表示の幅は `strdisplaywidth()` です。
- `vim.cmd` は Ex コマンドを実行します。`vim.cmd.edit(path)` のような書き方のほうが、文字列を組み立てるより安全です。
- 使い分けは「API にあれば API、無ければ `vim.fn`、Ex コマンドでしかできないことは `vim.cmd`」です。
- `vim.g`、`vim.b`、`vim.w`、`vim.v` で Vimscript の変数を読み書きします。

## 練習問題

1. `:= vim.api.nvim_buf_get_lines(0, -2, -1, false)` は何を返しますか。予想してから実行してください。
2. 今のバッファの最後の行の後ろに、`// end of file` という行を足す 1 行の Lua を書いてください。
3. カーソルのある行の文字の数を表示する `:LineChars` コマンドを作ってください（ヒント：`getline(".")` と `strchars()`）。
4. 16.7 節の `count_word()` を、同じ行番号が 2 回並ばないように直してください。
5. `:help nvim_buf_` まで打ってから `<C-d>` を押すと、どうなりますか。

（答えの例：1. 最後の 1 行だけが入ったテーブル。`-1` は「最後の行の次」、`-2` は「最後の行」を表すので、`[-2, -1)` は最後の行になる／2. `vim.api.nvim_buf_set_lines(0, -1, -1, false, { "// end of file" })`。始まりと終わりを同じ `-1`（最後の行の次）にすると、末尾に差し込まれる／3. `vim.api.nvim_create_user_command("LineChars", function() print(vim.fn.strchars(vim.fn.getline("."))) end, { desc = "カーソルのある行の文字の数" })`。`#vim.fn.getline(".")` にすると、日本語を含む行でバイト数になってしまう／4. 行番号を記録する前に、最後に記録した行番号と同じかを確かめる。`if found[#found] ~= lnum then table.insert(found, lnum) end` とし、回数は別の変数で数える／5. `nvim_buf_` で始まるヘルプの項目が一覧で表示される。名前の一部しか覚えていない関数を探すのに使える。`<Tab>` で 1 つずつ補完することもできる）

## 参照した情報源

- `:help api`、`:help api-indexing`（行は 0 から数えて終わりを含まないこと、カーソルとマークの例外）、`:help api-buffer`、`:help api-window`、`:help api-global`
- `:help dev-naming`、`:help dev-api-name`（API の名前の付け方と、使われる動詞）
- `:help nvim_buf_get_lines()`、`:help nvim_buf_set_lines()`（負の数の意味と、行の差し込み方）、`:help nvim_buf_line_count()`、`:help nvim_buf_get_name()`、`:help nvim_win_get_cursor()`、`:help nvim_win_set_cursor()`
- `:help vim.fn`（型の変換、`#` を含む関数の呼び方）、`:help lua-guide-vimscript`、`:help function-list`
- `:help expand()`、`:help <cword>`、`:help line()`、`:help col()`、`:help getline()`、`:help cursor()`、`:help strchars()`、`:help strdisplaywidth()`
- `:help vim.cmd()`（文字列の形とテーブルの形、`bang` の指定）、`:help :normal`
- `:help lua-vim-variables`、`:help vim.g`、`:help vim.b`、`:help vim.v`、`:help v:count`、`:help b:editorconfig`
- `:help 'shortmess'`（既定値に `S` が無く、検索の件数が表示されること）、`:help searchcount()`
- `:help vim.notify()`、`:help table.concat()`、`:help string.gmatch()`
