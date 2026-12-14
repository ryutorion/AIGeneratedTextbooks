# 第29章 extmark と仮想テキスト

> **この章のねらい**：バッファの中の位置に印を付ける **extmark** と、それを使ってファイルに無い文字を画面に表示する**仮想テキスト**を学びます。自分のプラグインのためのハイライトグループの作り方も身につけます。cxxkit.nvim には、Tree-sitter で関数を見つけて、関数ごとの行数を行末に表示する `:CxxFuncLines` を加えます。

これまでの章で、Neovim はファイルに無い文字をたくさん画面に出していました。LSP のエラーの説明（第20章）、gitsigns.nvim の行の左の記号（第25章）、clangd の引数の名前のヒントなどです。これらはすべて、この章で学ぶ extmark でできています。

## 29.1 何を作るか

C++ のコードレビューでは、「この関数は長すぎるので分けよう」という指摘がよく出ます。そこで、関数の 1 行目の行末に、その関数の行数を薄い色で表示する機能を作ります。

```cpp
void word_counter::add(std::string_view text)  17 行
{
    ...
}

std::size_t word_counter::count(std::string_view word) const  5 行
```

`17 行` の部分はファイルには書き込まれず、画面に表示されるだけです。行数が設定の値（既定は 40 行）を超える関数は、警告の色で表示します。

- `:CxxFuncLines` で、今のバッファの表示を切り替える。
- 表示している間は、編集に合わせて数え直す。
- 関数は、Tree-sitter の構文木から探す（第19章）。

## 29.2 extmark とは

**extmark** は、バッファの中の位置（行と桁）に付ける印です。第7章のマーク（`ma` で付ける `a` など）と似ていますが、次の点が違います。

- 数に制限が無く、プラグインが好きなだけ付けられる。
- 位置だけでなく、表示のしかた（文字を足す、色を付ける、記号を出す）を持たせられる。
- 前に行や文字を挿入すると、印もいっしょに動く。印の付いた行を消すと、印は消えた場所に寄る。

extmark は、必ず**名前空間**（`:help namespace`）に属します。名前空間は、プラグインごとに印をまとめておく入れ物です。cxxkit.nvim の印を消すときに、gitsigns.nvim の印まで消してしまわないように、自分の名前空間の印だけを扱います。

### 試してみる

textkit の `src\word_counter.cpp` を開き、次のコマンドを 1 行ずつ実行してください。`NS` と `ID` は、試すためだけのグローバル変数です。

```vim
:lua NS = vim.api.nvim_create_namespace("test")
:lua ID = vim.api.nvim_buf_set_extmark(0, NS, 0, 0, { virt_text = { { "← 1 行目", "Comment" } } })
```

1 行目の行末に、`← 1 行目` が薄い色で表示されます。`nvim_create_namespace(name)` は、名前に対応する名前空間の番号を返します。同じ名前で呼べば、いつも同じ番号が返ります。

`nvim_buf_set_extmark(buf, ns, row, col, opts)` は、`row` 行目の `col` 桁目に印を付け、その番号を返します。行も桁も 0 から数えます（`:help api-indexing`）。

カーソルを 1 行目に置いて `O` を押し、上に空の行を加えてから `Esc` で戻ってください。表示は、元の 1 行目（今の 2 行目）について動きます。印の今の位置は、次のように確かめられます。

```vim
:lua =vim.api.nvim_buf_get_extmark_by_id(0, NS, ID, {})
```

`{ 1, 0 }`（0 から数えて 1 行目、つまり 2 行目の 0 桁目）と表示されます。`u` で戻すと、印も 1 行目に戻ります。

最後に、名前空間の印をまとめて消します。

```vim
:lua vim.api.nvim_buf_clear_namespace(0, NS, 0, -1)
```

3 つ目と 4 つ目の引数は、消す行の範囲です（0 から数え、終わりは含まない。`-1` は最後まで）。`nvim_buf_del_extmark(buf, ns, id)` で、1 つだけ消すこともできます。

## 29.3 仮想テキストと色

`opts` に渡すキーで、印の表示のしかたが決まります。この章で使うのは、次のキーです。

| キー | 働き |
|---|---|
| `virt_text` | 表示する文字。`{ { 文字列, ハイライトグループ }, ... }` のように、色の違う部分を並べたリストで渡す |
| `virt_text_pos` | 表示する位置。`"eol"`（行末の 1 桁あと。既定）、`"eol_right_align"`（行末より右、ウィンドウの右端にそろえる）、`"right_align"`（ウィンドウの右端）、`"inline"`（`col` の位置に差し込み、うしろの文字を右にずらす）、`"overlay"`（`col` の位置に、元の文字の上から重ねる） |
| `end_row`、`end_col` | 印が範囲を持つときの終わりの位置 |
| `hl_group` | 範囲（`row`、`col` から `end_row`、`end_col` まで）に付ける色 |
| `sign_text` | 行の左の記号の列に出す 1〜2 文字 |
| `virt_lines` | 行の下（`virt_lines_above = true` なら上）に、仮想の行を足す |

`virt_text` に何重にも括弧があるのは、1 つの印で、色の違う文字を並べられるようにするためです。たとえば、`{ { "17", "WarningMsg" }, { " 行", "Comment" } }` とすると、数字だけを別の色で表示できます。

いくつか試してみましょう。

```vim
:lua vim.api.nvim_buf_set_extmark(0, NS, 0, 0, { virt_text = { { "右端" , "Comment" } }, virt_text_pos = "right_align" })
:lua vim.api.nvim_buf_set_extmark(0, NS, 0, 9, { virt_text = { { "[差し込み]", "Comment" } }, virt_text_pos = "inline" })
:lua vim.api.nvim_buf_set_extmark(0, NS, 0, 0, { end_col = 8, hl_group = "Search" })
```

1 行目は、ウィンドウの右端に文字を出します。2 行目は、1 行目の 10 桁目（0 から数えて 9）に文字を差し込みます。`#include ` の空白のうしろ、`"` の前に `[差し込み]` が入り、うしろの文字が右にずれて見えますが、ファイルの中身は変わっていません。カーソルを動かすと、差し込んだ文字の上には止まらないことがわかります。3 行目は、1 行目の先頭の 8 バイト（`#include`）に、検索の一致と同じ色を付けます。

カーソルを 1 行目に置いて `:Inspect` を実行すると、そこにある extmark が、名前空間の名前とともに表示されます。第19章では、Tree-sitter の色の出どころを調べるのに使いましたが、extmark の調べものにも使えます。

試し終わったら、`:lua vim.api.nvim_buf_clear_namespace(0, NS, 0, -1)` で消し、`:lua NS = nil ID = nil` で変数も消しておきましょう。

> LSP の診断の表示（第20章）、gitsigns.nvim の記号（第25章）、第8章の複数のカーソルの、追加のカーソルの表示も extmark です。第14章で作った `<Esc>` のキーマップが `nvim_buf_clear_namespace()` で `nvim.multicursor` の名前空間を消していたのは、追加のカーソルの印をまとめて消すためでした。

## 29.4 自分のハイライトグループを作る

`virt_text` に渡す色は、**ハイライトグループ**（第19章で `:Inspect` に表示された `@function` や `Comment` のような、色の名前）で指定します。上の例では Neovim にある `Comment` をそのまま使いました。しかしプラグインでは、自分の名前のグループを作り、それを使うのが作法です。利用者が「cxxkit の行数の表示だけ色を変えたい」と思ったときに、`Comment` の色を変えずに済むからです。

ハイライトグループは、`nvim_set_hl()` で作ります。

```lua
vim.api.nvim_set_hl(0, "CxxkitFunctionLines", { link = "Comment", default = true })
```

- **1 つ目の `0`**：すべてのウィンドウで使うグループにする指定です。
- **`link = "Comment"`**：色を直接決めず、`Comment` と同じ色にします（`:help :hi-link`）。これなら、どのカラースキームでも、そのカラースキームのコメントの色で表示されます。プラグインが `fg = "#888888"` のように色を決め打ちすると、背景の明るいカラースキームでは読めなくなることがあります。
- **`default = true`**：すでにこのグループが定義されていれば、何もしません（`:help :hi-default`）。利用者やカラースキームが先に色を決めていれば、そちらが使われます。

利用者は、自分の設定で次のように書けば、色を変えられます。

```lua
vim.api.nvim_set_hl(0, "CxxkitFunctionLines", { fg = "#7a88cf", italic = true })
```

### カラースキームを切り替えたとき

`:colorscheme` でカラースキームを切り替えると、カラースキームのファイルはたいてい最初に `:highlight clear` を実行します。`:highlight clear` は、Neovim にもともとあるグループを既定の色に戻し、あとから作られたグループを消します（`:help :hi-clear`）。cxxkit.nvim のグループも消えてしまうので、カラースキームが読み込まれたときに起きる `ColorScheme` の autocmd で、定義し直します。

```lua
local function set_highlights()
  vim.api.nvim_set_hl(0, "CxxkitFunctionLines", { link = "Comment", default = true })
  vim.api.nvim_set_hl(0, "CxxkitLongFunction", { link = "DiagnosticWarn", default = true })
end
set_highlights()
vim.api.nvim_create_autocmd("ColorScheme", { group = group, callback = set_highlights })
```

`CxxkitLongFunction` は、長すぎる関数に使うグループです。LSP の警告と同じ `DiagnosticWarn` の色（たいてい黄色）にします。

> グループの名前は、プラグインの名前で始めるのが習わしです（`:help group-name`）。ほかのプラグインのグループとぶつからず、telescope の `highlights` ピッカー（第22章）で `Cxxkit` と打てば、自分のグループの一覧も出せます。

## 29.5 Tree-sitter で関数を探す

関数がどこからどこまでかは、Tree-sitter の構文木を見ればわかります。第19章の `:InspectTree` で見たとおり、C++ の関数の定義は `function_definition` というノードです。構文木から特定のノードを探すには、**クエリ**（第19章で、nvim-treesitter-textobjects が使っていたもの）を使います。

```lua
local query = vim.treesitter.query.parse("cpp", "(function_definition) @func")
```

`(function_definition)` が「`function_definition` のノード」というパターン、`@func` がそれに付ける名前（キャプチャー）です。`vim.treesitter.query.parse(言語, クエリ)` は、文字列のクエリを、使える形に変換します。クエリの書き方は、第37章で詳しく扱います。

クエリを構文木に当てはめるには、次のようにします。`src\word_counter.cpp` を開いて、次の 4 行を `:lua` で 1 行ずつ実行してみてください。

```vim
:lua Q = vim.treesitter.query.parse("cpp", "(function_definition) @func")
:lua T = vim.treesitter.get_parser(0):parse()[1]
:lua for _, node in Q:iter_captures(T:root(), 0) do print(node:range()) end
:lua Q = nil T = nil
```

関数の定義ごとに、`8 0 24 1` のような 4 つの数が表示されます。`node:range()` が返す、始まりの行、始まりの桁、終わりの行、終わりの桁です（行も桁も 0 から数え、終わりの桁はその文字を含みません）。始まりの行が関数の 1 行目、終わりの行が閉じ括弧 `}` の行なので、`終わりの行 - 始まりの行 + 1` が関数の行数になります。

- **`vim.treesitter.get_parser(buf)`**：バッファのパーサーを返します。そのバッファの言語のパーサーが入っていなければ、`nil` を返します。第19章で入れた C++ のパーサーがあれば、C++ のバッファでは `nil` になりません。
- **`parser:parse()`**：バッファを構文解析して、構文木のリストを返します。C++ のファイルでは、`[1]` がファイル全体の構文木です。変更が無ければ、前回の結果を使うので速く済みます。
- **`query:iter_captures(node, buf)`**：`node` の下で、クエリに合ったノードを順に返すイテレーターです。1 つ目の値はキャプチャーの番号、2 つ目がノードです。

`most_common()` の中のラムダ式は `lambda_expression` という別のノードなので、数えられません。メンバー関数をクラスの中で定義している場合や、テンプレートの関数（`template_declaration` の中の `function_definition`）は数えられます。

## 29.6 lua/cxxkit/funclines.lua を書く

### 設定を加える

まず、`lua\cxxkit\config.lua` の既定の設定に、長すぎるとみなす行数を加えます。

```lua
  -- ソースとみなす拡張子（第27章で使う）
  source_extensions = { "cpp", "cxx", "cc", "c" },
  -- これより行数の多い関数を、目立つ色で表示する（第29章で使う）
  long_function_lines = 40,
}
```

### 本体

`lua\cxxkit\funclines.lua` を、次の内容で作ってください。

```lua
-- 関数ごとの行数を、関数の 1 行目の行末に表示する
local M = {}

local ns = vim.api.nvim_create_namespace("cxxkit.funclines")
local group = vim.api.nvim_create_augroup("cxxkit.funclines", { clear = true })

-- 表示に使うハイライトグループ。利用者やカラースキームが決めていれば、そちらを使う
local function set_highlights()
  vim.api.nvim_set_hl(0, "CxxkitFunctionLines", { link = "Comment", default = true })
  vim.api.nvim_set_hl(0, "CxxkitLongFunction", { link = "DiagnosticWarn", default = true })
end
set_highlights()
-- カラースキームを切り替えると定義が消えるので、そのたびに定義し直す
vim.api.nvim_create_autocmd("ColorScheme", { group = group, callback = set_highlights })

-- 言語ごとに、関数の定義を探すクエリを作って覚えておく
local queries = {}
local function get_query(lang)
  if queries[lang] == nil then
    local ok, query = pcall(vim.treesitter.query.parse, lang, "(function_definition) @func")
    queries[lang] = ok and query or false
  end
  return queries[lang] or nil
end

-- buf の表示を作り直す
function M.refresh(buf)
  vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)

  local parser = vim.treesitter.get_parser(buf)
  if not parser then
    return
  end
  local query = get_query(parser:lang())
  if not query then
    return
  end

  local limit = require("cxxkit.config").options.long_function_lines
  local tree = parser:parse()[1]
  for _, node in query:iter_captures(tree:root(), buf) do
    local start_row, _, end_row = node:range()
    local count = end_row - start_row + 1
    local hl = count > limit and "CxxkitLongFunction" or "CxxkitFunctionLines"
    vim.api.nvim_buf_set_extmark(buf, ns, start_row, 0, {
      virt_text = { { ("%d 行"):format(count), hl } },
      virt_text_pos = "eol",
    })
  end
end

-- 表示しているバッファの番号を覚えておく
local enabled = {}

function M.enable(buf)
  if not vim.treesitter.get_parser(buf) then
    vim.notify("cxxkit: このバッファの言語の Tree-sitter パーサーがありません", vim.log.levels.WARN)
    return
  end
  enabled[buf] = true
  M.refresh(buf)
  -- ノーマルモードで変更したときと、挿入モードを抜けたときに作り直す
  vim.api.nvim_create_autocmd({ "TextChanged", "InsertLeave" }, {
    group = group,
    buf = buf,
    callback = function()
      M.refresh(buf)
    end,
  })
  -- バッファが消えたら、覚えていた番号も消す
  vim.api.nvim_create_autocmd("BufWipeout", {
    group = group,
    buf = buf,
    callback = function()
      enabled[buf] = nil
    end,
  })
end

function M.disable(buf)
  enabled[buf] = nil
  vim.api.nvim_clear_autocmds({ group = group, buf = buf })
  vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
end

-- 表示を切り替える
function M.toggle(buf)
  if buf == 0 then
    buf = vim.api.nvim_get_current_buf()
  end
  if enabled[buf] then
    M.disable(buf)
  else
    M.enable(buf)
  end
end

return M
```

ポイントを見ていきます。

- **名前空間とグループはファイルの先頭で作る**：モジュールのファイルは、最初に `require()` されたときに 1 回だけ実行されます（第17章）。`ns` と `group` は、そのとき作られ、関数の中から使われます。名前空間の名前とグループの名前は、`cxxkit.funclines` のように、プラグインの名前で始めます。
- **作り直すときは、全部消してから付け直す**：`refresh()` は、まず自分の名前空間の印を全部消し、関数ごとに付け直します。1 つずつ差分を取って直すより簡単で、数百の関数があっても十分に速く済みます。
- **`get_query()` で覚えておく**：クエリの変換は、`refresh()` のたびにやり直す必要が無いので、言語ごとに 1 回だけ作ってテーブルに覚えます。C++ の `static` なキャッシュと同じ考え方です。`pcall()`（第13章）で包んでいるのは、`function_definition` というノードの無い言語のパーサーだと、クエリの変換がエラーになるからです。変換できなかった言語には `false` を入れておき、次から試さないようにします。`nil` だと「まだ試していない」と区別できないので、`false` を使います。
- **`parser:lang()`**：パーサーの言語の名前（`"cpp"` や `"c"`）を返します。C のファイルでは C のパーサーで、同じクエリが使えます。
- **`node:range()` の値を 3 つだけ受け取る**：Lua では、関数が返す値のうち、受け取る変数の数だけが使われます。2 つ目（始まりの桁）は使わないので、`_` で受けます。
- **`enabled` に本当の番号を入れる**：`toggle(0)` と呼ばれたときは、`nvim_get_current_buf()` で今のバッファの本当の番号に置き換えます。`0` を `enabled` のキーにしてしまうと、どのバッファで有効にしたのかわからなくなるからです。autocmd の関数の中の `buf` も、このときの本当の番号を覚えています（第13章のクロージャー）。
- **バッファだけの autocmd**：`buf = buf` を付けた autocmd は、そのバッファでだけ動きます（第25章）。`disable()` では、`nvim_clear_autocmds()` で、そのバッファの、このグループの autocmd だけを消します。
- **`TextChanged` と `InsertLeave`**：`TextChanged` は、ノーマルモードでの変更（`dd`、`p`、`u` など）のあとに起きます。挿入モードの間の変更（`TextChangedI`）では作り直さず、挿入モードを抜けたときにまとめて作り直します。1 文字打つたびに構文木を調べ直さないためです。

### コマンドとキーマップ

`ftplugin\c.lua` の最後に、次を加えます。

```lua
vim.api.nvim_buf_create_user_command(0, "CxxFuncLines", function()
  require("cxxkit.funclines").toggle(0)
end, { desc = "関数ごとの行数の表示を切り替える" })

vim.keymap.set("n", "<Plug>(CxxFuncLines)", function()
  require("cxxkit.funclines").toggle(0)
end, { buf = 0, desc = "関数ごとの行数の表示を切り替える" })
```

自分の設定の `after\ftplugin\cpp.lua` には、キーを加えます。表示を切り替えるキーは、第25章の `<leader>tf`（保存のときの整形）や `<leader>tb`（行の作者）と同じく、`<leader>t` で始めます。`l` は lines の頭文字です。

```lua
-- 関数ごとの行数の表示を切り替える（cxxkit.nvim、第29章）
vim.keymap.set("n", "<leader>tl", "<Plug>(CxxFuncLines)", { buf = 0, desc = "関数の行数の表示を切り替える" })
```

## 29.7 試す

`:restart` して、`src\word_counter.cpp` を開きます。

1. `<leader>tl` を押します。各関数の 1 行目の行末に、`17 行`、`5 行` のような表示が出ます（数は、これまでの章でファイルをどう変えたかによって少し違います）。
2. `add()` の中の行で `yyp` を押して、行を 1 つ増やします。`add()` の行数が 1 つ増えます。`u` で戻すと、元に戻ります。
3. 挿入モードで行を増やしている間は、数は変わりません。`Esc` で抜けたときに数え直されます。
4. 長い関数の色を確かめるため、一時的に基準を下げます。`:lua require("cxxkit").setup({ long_function_lines = 10 })` を実行してから、`<leader>tl` を 2 回押して表示を作り直してください。`add()` だけが警告の色になります。確かめたら、`:lua require("cxxkit").setup({})` で戻しておきましょう（第26章のとおり、`setup()` は既定の設定に重ねるので、空のテーブルで既定に戻ります）。
5. カーソルを関数の 1 行目に置いて `:Inspect` を実行すると、`cxxkit.funclines` の名前空間の extmark と、`CxxkitFunctionLines` のグループが表示されます。
6. `:colorscheme default` で付属のカラースキームに切り替えても、行数は表示されたままで、新しいカラースキームのコメントの色になります。`:colorscheme tokyonight` で戻します。
7. `<leader>tl` をもう一度押すと、表示が消えます。

`include\textkit\word_counter.h` で `<leader>tl` を押しても、何も表示されません。textkit のヘッダーは、関数を宣言しているだけで、定義していないからです。

### Git に記録する

```powershell
cd $env:USERPROFILE\src\cxxkit.nvim
git add .
git commit -m ":CxxFuncLines で関数ごとの行数を表示する"
```

## 29.8 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `cxxkit: このバッファの言語の Tree-sitter パーサーがありません` と出る | C++ のパーサーが入っていない。`:checkhealth nvim-treesitter` で確かめ、第19章の手順で入れる |
| 何も表示されないが、エラーも出ない | `:InspectTree` で、関数が `function_definition` のノードになっているかを確かめる。マクロで包まれた関数などは、構文木が崩れて見つからないことがある |
| 表示が二重になる | `nvim_buf_clear_namespace()` で消している名前空間と、`nvim_buf_set_extmark()` で付けている名前空間が違う。どちらも同じ `ns` を使う |
| 行数の色が、カラースキームを変えると普通の文字の色になる | `ColorScheme` の autocmd で定義し直していない |
| `:Reload cxxkit` のあと、`<leader>tl` を 1 回押しても表示が消えない | 読み込み直すと `enabled` が空になり、「表示していない」状態から始まる。もう一度押せば、表示を作り直す。そのあとは切り替えられる |

## まとめ

- extmark は、バッファの位置に付ける印で、編集に合わせて動きます。`nvim_buf_set_extmark()` で付け、`nvim_buf_clear_namespace()` でまとめて消します。
- extmark は名前空間に属します。プラグインは自分の名前空間を `nvim_create_namespace()` で作り、自分の印だけを扱います。
- `virt_text` と `virt_text_pos` で、ファイルに無い文字を行末や行の途中に表示できます。`hl_group` で範囲に色を付けられます。
- プラグインの色は、`nvim_set_hl()` で自分の名前のハイライトグループを作り、`link` と `default = true` で既存の色につなぎます。`ColorScheme` の autocmd で定義し直します。
- Tree-sitter のクエリを `vim.treesitter.query.parse()` で作り、`iter_captures()` で構文木からノードを探せます。`node:range()` で、ノードの範囲がわかります。
- バッファだけの機能は、バッファの番号をキーにしたテーブルと、`buf` を付けた autocmd で管理します。

次の章では、時間のかかる処理で Neovim を止めないための、非同期の処理を学びます。

## 練習問題

1. 行数を行末ではなく、ウィンドウの右端に表示するには、`refresh()` のどこを変えればよいでしょうか。
2. 長い関数の 1 行目に、行数の表示に加えて、行の左の記号の列に `!` を出したいとします。`nvim_buf_set_extmark()` に何を加えればよいでしょうか。
3. 関数の 1 行目の行末ではなく、閉じ括弧 `}` の行の行末に `// 17 行` のように表示するには、どこを変えればよいでしょうか。
4. `refresh()` の中で `nvim_buf_clear_namespace()` を呼ばないと、どうなりますか。
5. `CxxkitLongFunction` を、太字の赤い文字にしたいとします。自分の設定のどこに、何を書けばよいでしょうか。カラースキームを切り替えても色が戻らないようにしてください。

（答えの例：1. `virt_text_pos = "right_align"` にする。`"eol_right_align"` にすると、行が長いときに行末より右に出る／2. 長い関数のときだけ、`opts` に `sign_text = "!"` と `sign_hl_group = "CxxkitLongFunction"` を加える。`opts` のテーブルを先に作り、`if count > limit then opts.sign_text = "!" end` のように足す。第14章で `signcolumn` を `yes` にしたので、記号の列は常にある／3. `nvim_buf_set_extmark()` の行を `end_row` にし、`virt_text` を `{ { ("// %d 行"):format(count), hl } }` にする／4. 数え直すたびに印が増え、1 つの行に `17 行 17 行 18 行` のように並ぶ。名前空間の印は、消さない限り残り続ける／5. カラースキームを読み込んだあとに定義するため、`ColorScheme` の autocmd で `vim.api.nvim_set_hl(0, "CxxkitLongFunction", { fg = "red", bold = true })` とする。この autocmd は、カラースキームを読み込む前（`lua\my\autocmds.lua` など）に作っておく。`default = true` を付けないので、cxxkit.nvim の定義より優先される。cxxkit.nvim の autocmd と、どちらが先に実行されても、cxxkit.nvim の側は `default = true` なので上書きしない）

## 参照した情報源

- `:help extmark`、`:help api-extended-marks`、`:help namespace`、`:help api-indexing`
- `:help nvim_create_namespace()`、`:help nvim_buf_set_extmark()`（`virt_text`、`virt_text_pos` の `"eol"`、`"eol_right_align"`、`"right_align"`、`"inline"`、`"overlay"`、`end_row`、`end_col`、`hl_group`、`sign_text`、`sign_hl_group`、`virt_lines`）、`:help virtual-text`、`:help nvim_buf_get_extmark_by_id()`、`:help nvim_buf_del_extmark()`、`:help nvim_buf_clear_namespace()`、`:help :Inspect`
- `:help nvim_set_hl()`（`link`、`default`）、`:help :hi-link`、`:help :hi-default`、`:help :hi-clear`（あとから作られたグループが消されること）、`:help :colorscheme`、`:help ColorScheme`、`:help group-name`、`:help hl-DiagnosticWarn`
- `:help treesitter-query`、`:help vim.treesitter.query.parse()`、`:help Query:iter_captures()`、`:help vim.treesitter.get_parser()`（パーサーを作れなければ `nil` を返すこと）、`:help LanguageTree:parse()`、`:help LanguageTree:lang()`、`:help TSNode:range()`、`:help :InspectTree`
- `:help nvim_create_augroup()`、`:help nvim_create_autocmd()`、`:help nvim_clear_autocmds()`（`buf`）、`:help TextChanged`、`:help InsertLeave`、`:help BufWipeout`
- `:help news`（0.13 で、autocmd の関数の `buffer` が `buf` になったこと）
