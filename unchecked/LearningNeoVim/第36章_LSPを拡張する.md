# 第36章 LSPを拡張する

> **この章のねらい**：プラグインから言語サーバーに直接問い合わせる方法を学びます。cxxkit.nvim の `:CxxSwitch` を、clangd に対になるファイルを尋ねるように変え、clangd が理解した構文木（AST）を表示する `:CxxAst` を加えます。

第20章では、clangd を Neovim につなぎ、`grr` や `grn` のようなキーで、定義へのジャンプや名前の変更をしました。あのキーが呼んでいる `vim.lsp.buf.references()` などの関数は、どれも clangd に**リクエスト**を送り、返ってきた**レスポンス**を画面に出しています。

同じことは、プラグインからもできます。LSP の決まりにある問い合わせだけでなく、clangd が独自に用意している問い合わせも送れます。この章では、そのうちの 2 つを使います。

- **対になるファイル**：clangd は、`compile_commands.json` とプロジェクトのインデックスを知っているので、フォルダーの構成が複雑なプロジェクトでも、ヘッダーとソースの正しい組を答えられます。第27章で約束したとおり、`:CxxSwitch` はまず clangd に尋ねるようにします。
- **AST**：clangd は、コンパイラーの clang と同じ解析をしているので、Tree-sitter（第19章）では見えない情報を知っています。暗黙の型変換や、メンバー変数の前に隠れている `this` などです。第19章で約束したとおり、`:InspectTree` の構文木と見比べます。

## 36.1 リクエストとレスポンス

LSP のやり取りは、次の形をしています。

1. Neovim が、**メソッド**（問い合わせの種類。`textDocument/definition` など）と**パラメーター**（どのファイルの、どの位置か、など）を送る。
2. 言語サーバーが、**結果**（定義の位置など）か、**エラー**を返す。

Neovim は、返事を待たずに先へ進みます。返事が届いたら、リクエストを送るときに渡しておいた関数を呼びます。この関数を**ハンドラー**と呼びます（`:help lsp-handler`）。第30章の `vim.system()` の、終わったときに呼ぶ関数と同じ考え方です。

### クライアントを見つける

Neovim の中で、つながっている言語サーバーの 1 つ 1 つを**クライアント**と呼びます。`vim.lsp.get_clients()` で取り出せます（`:help vim.lsp.get_clients()`）。

```lua
local client = vim.lsp.get_clients({ bufnr = 0, name = "clangd" })[1]
```

`bufnr` で「このバッファにつながっている」、`name` で「`clangd` という名前の」クライアントに絞り込んでいます。名前は、第20章の `vim.lsp.enable("clangd")` で有効にした設定の名前です。つながっていなければ、空のリストが返るので、`[1]` は `nil` になります。

### リクエストを送る

クライアントの `request()` で、リクエストを送ります（`:help Client:request()`）。

```lua
client:request(メソッド, パラメーター, ハンドラー, バッファ)
```

ハンドラーは、次の 3 つの引数で呼ばれます（`:help lsp-handler`）。

| 引数 | 意味 |
|---|---|
| `err` | 失敗したときのエラーの情報（`code` と `message`）。成功したときは `nil` |
| `result` | 結果。中身はメソッドごとに決まっている |
| `ctx` | リクエストの情報。`method`、`client_id`、`bufnr`、`params` など |

ハンドラーは、Neovim の API を呼べる場所で呼ばれます。Neovim が、ハンドラーを呼ぶ前に `vim.schedule()` と同じことをしているからです。第30章の `vim.system()` の関数とは違い、自分で `vim.schedule()` に包む必要はありません。

> **メモ**：`vim.lsp.buf_request()` という関数もあります。こちらは、バッファにつながっている**すべて**のクライアントに同じリクエストを送ります。C++ のファイルには、clangd のほかに、たとえば文章の誤りを調べる言語サーバーがつながっていることもあります。clangd にしかわからない問い合わせは、clangd のクライアントを選んで `client:request()` で送ります。

### 試しに送る

textkit の `src\word_counter.cpp` を開き、clangd がつながったら（`:checkhealth vim.lsp` で確かめられます）、次を実行してみてください。1 行で入力します。

```vim
:lua vim.lsp.get_clients({ bufnr = 0, name = "clangd" })[1]:request("textDocument/switchSourceHeader", vim.lsp.util.make_text_document_params(0), function(err, result) print(vim.inspect(err), result) end, 0)
```

少しすると、次のように表示されます。

```
nil file:///C:/Users/<ユーザー名>/src/textkit/include/textkit/word_counter.h
```

（URI の書き方は、おおよそです。ドライブ名の `:` が `%3A` になっていることもあります。）

`nil` はエラーが無いこと、そのあとが結果です。clangd は、対になるファイルを、`file:///` で始まる **URI** で返します。LSP では、ファイルを URI で表す決まりです。

`vim.lsp.util.make_text_document_params(0)` は、今のバッファを表す `{ uri = "file:///..." }` というテーブルを作ります（`:help vim.lsp.util.make_text_document_params()`）。LSP の決まりでは、`TextDocumentIdentifier` と呼ばれる形です。

### 言語サーバーができること

言語サーバーは、つながったときに、自分ができることの一覧を Neovim に知らせます。これを**サーバーの機能**（server capabilities）と呼び、`client.server_capabilities` で読めます。

```vim
:lua =vim.lsp.get_clients({ bufnr = 0, name = "clangd" })[1].server_capabilities.astProvider
```

`true` と出れば、この clangd は AST の問い合わせに答えられます。

LSP の決まりにあるメソッドなら、`client:supports_method()` で、答えられるかを確かめられます（`:help Client:supports_method()`）。ただし、この関数は、LSP の決まりに無いメソッドには、いつも `true` を返します。clangd 独自のメソッドは、clangd の説明にある機能の名前（AST なら `astProvider`）を、`server_capabilities` で直接見ます。

## 36.2 clangd の拡張

clangd は、LSP の決まりに無い機能を、**拡張**として用意しています。一覧は、clangd の Web サイトの「Protocol extensions」のページにあります。この章で使うのは、次の 2 つです。

| メソッド | パラメーター | 結果 |
|---|---|---|
| `textDocument/switchSourceHeader` | 開いているファイル（`TextDocumentIdentifier`） | 対になるファイルの URI。決められなければ空の文字列 |
| `textDocument/ast` | 開いているファイルと、範囲（`range`） | 範囲を含むノードを根とする、AST のノードの木 |

AST のノードは、次の項目を持つテーブルです。

| 項目 | 意味 |
|---|---|
| `role` | おおまかな種類。`expression`（式）、`statement`（文）、`type`（型）、`declaration`（宣言）など |
| `kind` | 細かな種類。`BinaryOperator` など。clang のクラスの名前から、`Expr` などの末尾を除いたもの |
| `detail` | 補足。`BinaryOperator` なら演算子（`+` など）。無いこともある |
| `arcana` | clang の `-ast-dump` に似た、1 行の詳しい情報。一部のノードだけにある |
| `range` | そのノードを作ったソースの範囲。暗黙のノードや、マクロから作られたノードには無い |
| `children` | 子のノードのリスト。無いこともある |

clangd の説明には、「これらの拡張は、変わったり無くなったりすることがある。使うときは、思った形でなくても、うまく立ち直るようにしてほしい」と書かれています。そこで cxxkit.nvim では、結果を使う前に、`type()` で形を確かめます。思った形でなければ、エラーにせず、ファイル名で探す方法に戻ったり、メッセージを出したりします。

> **メモ**：nvim-lspconfig（第20章）を入れると、clangd 用の `:LspClangdSwitchSourceHeader` のようなコマンドが加わります。中身は、この章と同じリクエストです。本書の設定では nvim-lspconfig を使っていないので、cxxkit.nvim に作ります。

## 36.3 lua\cxxkit\lsp.lua

`lua\cxxkit\lsp.lua` を次の内容で作ってください。clangd への問い合わせは、すべてこのモジュールにまとめます。

```lua
-- clangd に、LSP の決まりには無い、clangd 独自の問い合わせをする
local M = {}

---------------------------------------------------------------------------
-- 結果を読む関数。Neovim の画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- clangd が返した AST のノードを、表示する行のリストにする
-- 返すのは、行のリストと、行ごとのノードの範囲（LSP の Range。無いノードは false）のリスト
function M.format_ast(root)
  local lines, ranges = {}, {}
  local function add(node, depth)
    local line = string.rep("  ", depth) .. node.kind
    if type(node.detail) == "string" and node.detail ~= "" then
      line = line .. " " .. node.detail
    end
    table.insert(lines, line)
    -- マクロから作られたノードなどには、範囲が無い
    table.insert(ranges, type(node.range) == "table" and node.range or false)
    for _, child in ipairs(type(node.children) == "table" and node.children or {}) do
      add(child, depth + 1)
    end
  end
  add(root, 0)
  return lines, ranges
end

---------------------------------------------------------------------------
-- clangd に問い合わせる
---------------------------------------------------------------------------

-- バッファ buf につながっている clangd のクライアントを返す。無ければ nil
function M.clangd(buf)
  return vim.lsp.get_clients({ bufnr = buf, name = "clangd" })[1]
end

-- バッファ buf と対になるファイルを clangd に尋ね、終わったら on_done(パス) を呼ぶ
-- clangd が答えられなかったときは on_done(nil) を呼ぶ
-- clangd がつながっていなくて、尋ねられなかったときは false を返す（on_done は呼ばない）
function M.switch_source_header(buf, on_done)
  local client = M.clangd(buf)
  if not client then
    return false
  end
  local params = vim.lsp.util.make_text_document_params(buf)
  return client:request("textDocument/switchSourceHeader", params, function(err, result)
    -- 見つからないときは、空の文字列か null が返ってくる
    if err or type(result) ~= "string" or result == "" then
      on_done(nil)
    else
      on_done(vim.uri.to_fname(result))
    end
  end, buf)
end

-- バッファ buf の AST を clangd に尋ね、フローティングウィンドウに表示する
-- line1、line2 を渡せば、その行の範囲の AST を、省けばカーソルの位置の AST を尋ねる
function M.ast(buf, line1, line2)
  if buf == 0 then
    buf = vim.api.nvim_get_current_buf()
  end
  local log = require("cxxkit.log")
  local client = M.clangd(buf)
  if not client then
    log.warn("このバッファには clangd がつながっていません")
    return
  end
  -- clangd は、AST を返せることを、サーバーの機能の astProvider で知らせる
  if not client.server_capabilities.astProvider then
    log.warn("この clangd は AST を返せません")
    return
  end

  local params
  if line1 then
    -- 行の範囲は、line1 の行頭から、line2 の次の行の行頭まで
    -- 桁が 0 なので、文字の数え方（position encoding）を気にしなくてよい
    params = {
      textDocument = vim.lsp.util.make_text_document_params(buf),
      range = {
        start = { line = line1 - 1, character = 0 },
        ["end"] = { line = line2, character = 0 },
      },
    }
  else
    params = vim.lsp.util.make_range_params(0, client.offset_encoding)
  end

  local tick = vim.api.nvim_buf_get_changedtick(buf)
  client:request("textDocument/ast", params, function(err, result)
    if err then
      log.error("clangd が AST を返せませんでした：" .. err.message)
      return
    end
    if type(result) ~= "table" then
      log.warn("この位置には、AST のノードがありません")
      return
    end
    if vim.api.nvim_get_current_buf() ~= buf then
      return -- 待っている間に、ほかのバッファへ移った
    end
    if vim.api.nvim_buf_get_changedtick(buf) ~= tick then
      log.warn("待っている間にバッファが変わったので、表示しませんでした")
      return
    end

    local lines, ranges = M.format_ast(result)
    local uri = params.textDocument.uri
    local float_buf, float_win = require("cxxkit.ui").float(lines, { title = "AST" })
    -- <CR> で、カーソルの行のノードの位置へ移る
    vim.keymap.set("n", "<CR>", function()
      local range = ranges[vim.api.nvim_win_get_cursor(float_win)[1]]
      if not range then
        log.warn("このノードには、ソースの位置がありません")
        return
      end
      vim.api.nvim_win_close(float_win, true)
      vim.lsp.util.show_document({ uri = uri, range = range }, client.offset_encoding, { focus = true })
    end, { buf = float_buf, nowait = true, desc = "ノードの位置へ移る" })
  end, buf)
end

return M
```

### AST を行にする

`M.format_ast()` は、AST の木を、字下げした行のリストに直します。木をたどる関数 `add()` は、自分自身を呼んで子のノードをたどります（再帰）。C++ で木を表示するときと同じ形です。

行ごとに、そのノードのソースの範囲も覚えておきます。表示した行で `<CR>` を押したときに、その位置へ移るためです。範囲の無いノードは `false` にします。`nil` にしないのは、Lua のテーブルに `nil` を入れると、そこで「穴」があいて、`#` や `ipairs()` が正しく働かなくなるからです（第13章）。

`type(node.detail) == "string"` のように、項目の型を確かめてから使っています。36.2 節のとおり、clangd の拡張は形が変わるかもしれないからです。JSON の `null` は、`nil` ではなく `vim.NIL` という特別な値になることもあるので（`:help vim.NIL`）、「`nil` でなければ使う」ではなく、「文字列なら使う」と書いています。

### 対になるファイルを尋ねる

`M.switch_source_header()` は、36.1 節で試したリクエストを関数にしたものです。戻り値と、`on_done` の呼ばれ方を、次のように分けています。

- clangd がつながっていない：すぐに `false` を返す。`on_done` は呼ばない。
- clangd に尋ねた：`request()` の結果（`true`）を返す。答えが届いたら、見つかればパスを、見つからなければ `nil` を渡して `on_done` を呼ぶ。

呼ぶ側は、`false` が返ったらすぐにファイル名で探し、そうでなければ `on_done` を待ちます（36.4 節）。

URI をファイルのパスに直すのは、`vim.uri.to_fname()` です（`:help vim.uri.to_fname()`）。Neovim 0.13 で URI を扱う関数が `vim.uri` にまとめられ、前からあった `vim.uri_to_fname()` は、この名前に変わりました（`:help deprecated`）。古い記事やプラグインでは前の名前を見かけますが、本書では新しい名前を使います。

### AST を尋ねる

`M.ast()` は、範囲を決めて `textDocument/ast` を送り、結果を第28章の `ui.float()` で表示します。

範囲には、2 通りあります。

- **行の範囲**（`:'<,'>CxxAst` のように範囲を付けたとき）：`line1` の行頭から、`line2` の次の行の行頭まで。LSP の行と桁は、Neovim の API と同じく 0 から数えます（35.1 節）。
- **カーソルの位置**（範囲を付けないとき）：`vim.lsp.util.make_range_params()` で作ります（`:help vim.lsp.util.make_range_params()`）。カーソルの位置から始まり、同じ位置で終わる範囲です。

2 つ目の引数の `client.offset_encoding` は、桁の数え方です。LSP の桁は、行の先頭からの「文字の数」ですが、何を 1 文字と数えるか（UTF-8 のバイト、UTF-16 の単位、UTF-32 の単位）を、クライアントとサーバーがつながるときに決めます（`:help vim.lsp.Client`）。日本語のコメントがある行では、数え方によって桁が変わります。`make_range_params()` は、決まった数え方で桁を数えるので、ずれません。行の範囲のほうは桁が 0 なので、数え方を気にしなくて済みます。

答えを待っている間に、利用者がほかのバッファへ移ったり、バッファを書き換えたりすることもあります。そのときは表示しません。第35章と同じく、`changedtick` で確かめています。

### ノードの位置へ移る

表示したフローティングウィンドウには、`<CR>` のキーマップを加えます。カーソルの行のノードの範囲を取り出し、ウィンドウを閉じてから、`vim.lsp.util.show_document()` でその位置へ移ります（`:help vim.lsp.util.show_document()`）。この関数は、LSP の範囲を、桁の数え方に合わせてバッファの位置に直し、カーソルを動かします。

`ui.float()` は、第28章から、作ったバッファとウィンドウを返していたので、そのまま使えます。

## 36.4 :CxxSwitch を clangd に任せる

`lua\cxxkit\switch.lua` の `M.switch()` を、2 つに分けます。これまでの、ファイル名で探して開く部分は `switch_by_name()` という内部の関数にし、`M.switch()` は、まず clangd に尋ねるようにします。

```lua
-- ファイル名を頼りに、path と対になるファイルを探して開く（第27章、第28章）
local function switch_by_name(path)
  local found = M.find_counterparts(path)
  if #found == 0 then
    ask_new(path)
  elseif #found == 1 then
    open(found[1])
  else
    vim.ui.select(found, {
      prompt = "開くファイルを選んでください",
      format_item = display_path,
      kind = "cxxkit.switch",
    }, function(choice)
      if choice then
        open(choice)
      end
    end)
  end
end

-- 今のバッファと対になるファイルを開く
-- clangd がつながっていれば、まず clangd に尋ね、答えられなければファイル名で探す（第36章）
function M.switch()
  local buf = vim.api.nvim_get_current_buf()
  local path = vim.api.nvim_buf_get_name(buf)
  if path == "" then
    require("cxxkit.log").warn("このバッファにはファイル名がありません")
    return
  end

  if require("cxxkit.config").options.switch_with_clangd then
    local asked = require("cxxkit.lsp").switch_source_header(buf, function(found)
      if vim.api.nvim_get_current_buf() ~= buf then
        return -- 答えを待っている間に、ほかのバッファへ移った
      end
      if found then
        open(found)
      else
        switch_by_name(path)
      end
    end)
    if asked then
      return
    end
  end
  switch_by_name(path)
end
```

clangd が答えられなかったとき（`found` が `nil`）や、clangd がつながっていないとき（`asked` が `false`）は、これまでと同じくファイル名で探します。clangd が起動したばかりで、まだプロジェクトを読み込んでいないときなども、答えが空になることがあるので、この戻り方は大事です。

答えを待っている間に、利用者がほかのバッファへ移っていたら、何もしません。移った先で、急に別のファイルが開くと驚くからです。

### 設定

`lua\cxxkit\config.lua` の既定の設定に、`skip_dirs` の次に 1 行加えます。

```lua
  -- clangd がつながっていれば、対になるファイルを clangd に尋ねる（第36章で使う）
  switch_with_clangd = true,
```

`M.validate()` には、次を加えます。

```lua
  vim.validate("opts.switch_with_clangd", options.switch_with_clangd, "boolean")
```

`:CxxSwitch` の設定（`header_extensions` など）は、第27章から入れ子にせずに置いているので、これも同じ高さに置きました。第32章で決めた「機能ごとの設定は入れ子にする」は、第33章からの新しい機能の決まりです。

`false` にすれば、これまでどおりファイル名だけで探します。clangd の答えが思ったファイルでないプロジェクトのための、逃げ道です。

## 36.5 :CxxAst

`:CxxAst` は、1 つのファイルにかかわるコマンドなので、`ftplugin\c.lua` で作ります。`:CxxTidy` のあと、`:CxxFormat` の前に、次を加えます。

```lua
-- clangd に AST を尋ねて表示する。範囲を付けると、その行の AST を尋ねる
vim.api.nvim_buf_create_user_command(0, "CxxAst", function(args)
  if args.range > 0 then
    require("cxxkit.lsp").ast(0, args.line1, args.line2)
  else
    require("cxxkit.lsp").ast(0)
  end
end, { range = true, desc = "clangd に AST を尋ねて表示する" })

vim.keymap.set("n", "<Plug>(CxxAst)", function()
  require("cxxkit.lsp").ast(0)
end, { buf = 0, desc = "カーソルの位置の AST を表示する" })

-- ビジュアルモードで : を打つと、選んだ行の範囲 '<,'> が入る
vim.keymap.set("x", "<Plug>(CxxAst)", ":CxxAst<CR>", { buf = 0, desc = "選んだ行の AST を表示する" })
```

`range = true` を付けると、コマンドに行の範囲を付けられるようになります（`:help :command-range`）。範囲を付けて実行されたかは、`args.range` でわかります。`0` なら範囲なし、`1` か `2` なら範囲ありで、そのときは `args.line1` と `args.line2` に、範囲の最初と最後の行番号が入ります（`:help nvim_create_user_command()`）。

ビジュアルモードの `<Plug>(CxxAst)` は、関数ではなく、`:CxxAst<CR>` というキーの並びにしています。ビジュアルモードで `:` を押すと、コマンドラインに `:'<,'>` が入るので、選んだ行の範囲で `:CxxAst` が実行されます（第9章）。

### ヘルスチェックと :CxxkitInfo

`lua\cxxkit\health.lua` には、clang-tidy の確かめのあとに、clangd の確かめを加えます。

```lua
  if vim.fn.executable("clangd") == 1 then
    local result = vim.system({ "clangd", "--version" }, { text = true }):wait()
    local version = vim.iter(vim.split(result.stdout or "", "\n")):find(function(line)
      return line:find("version") ~= nil
    end)
    health.ok("clangd: " .. vim.trim(version or ""))
  else
    health.warn(
      "clangd が見つかりません。:CxxAst は使えません。:CxxSwitch はファイル名だけで探します",
      "第20章の手順で LLVM を入れ、その bin フォルダーを PATH に加えてください"
    )
  end
```

`clangd` が PATH にあっても、そのバッファにつながっているとは限りません（第20章の設定を消していたり、`:lsp disable` で止めていたりするかもしれません）。そこで `lua\cxxkit\init.lua` の `info()` に、今のバッファにつながっているかを加えます。

```lua
    local clangd = require("cxxkit.lsp").clangd(0)
    table.insert(lines, "clangd：" .. (clangd and "つながっています" or "つながっていません"))
```

### ヘルプと設計メモ

`doc\cxxkit.txt` には、次を加えます。全体は見本の `samples\cxxkit.nvim\ch36` にあります。

- 「はじめに」に、clangd の AST を表示できること。
- 「設定」に `*cxxkit-config-switch_with_clangd*` の項。
- `:CxxSwitch` の説明に、まず clangd に尋ねること。
- 「コマンド」に `:[range]CxxAst`、「キーマップ」に `<Plug>(CxxAst)`。

```
:[range]CxxAst						*:CxxAst*
    clangd に、カーソルの位置の AST（Clang の構文木）を尋ね、フローティ
    ングウィンドウに表示します。[range] を付けると、その行の範囲の AST
    を尋ねます。表示した行で <CR> を押すと、そのノードの位置へ移ります。
    clangd がつながっている必要があります。
```

`DESIGN.md` の決まりには、次を加えます。

```markdown
- clangd への問い合わせは `cxxkit.lsp` にまとめる（第36章）。clangd がつながっていなくても、ほかの機能は動くようにする。
  clangd に頼る機能は、つながっているかを使うときに確かめる（起動のときには確かめない）。
```

### 自分の設定

自分の設定（`samples\nvim-config\ch36`）の `after\ftplugin\cpp.lua` に、キーマップを加えます。ノーマルモードとビジュアルモードの両方に割り当てます。

```lua
-- clangd に AST を尋ねて表示する（cxxkit.nvim、第36章）。ビジュアルモードでは選んだ行の AST
vim.keymap.set({ "n", "x" }, "<leader>ca", "<Plug>(CxxAst)", { buf = 0, desc = "AST を表示する" })
```

## 36.6 LspAttach を使わない理由

第20章の自分の設定では、`LspAttach` の autocmd で、言語サーバーがつながったバッファにだけキーマップを作りました（`:help LspAttach`）。`ev.data.client_id` でクライアントがわかるので、cxxkit.nvim でも、clangd がつながったときにだけ `:CxxAst` を作ることはできます。

```lua
vim.api.nvim_create_autocmd("LspAttach", {
  callback = function(ev)
    local client = vim.lsp.get_client_by_id(ev.data.client_id)
    if client and client.name == "clangd" and client.server_capabilities.astProvider then
      -- ここで、このバッファに :CxxAst を作る
    end
  end,
})
```

この章では、そうしませんでした。理由は 2 つあります。

- **コマンドがあったり無かったりする**：clangd が起動するまでの数秒の間や、clangd を止めたあとに `:CxxAst` を打つと、「そんなコマンドは無い」というエラーになります。利用者には、clangd を待つべきなのか、cxxkit.nvim の入れ方が間違っているのか、区別がつきません。コマンドはいつでもあり、使ったときに「このバッファには clangd がつながっていません」と出るほうが、何をすればよいかがわかります。
- **後片付けが要る**：clangd が離れたら（`LspDetach`）、作ったコマンドを消す必要があります。`:lsp restart` のように、つながり直すこともあります。

自分の設定のキーマップのように、利用者が「つながったら、こうしたい」と決めるところでは、`LspAttach` が向いています。プラグインが用意する機能は、使ったときに確かめるほうが単純です。`DESIGN.md` の「使うときに確かめる」は、このことを書いたものです。

## 36.7 読まないもの

- **`role` と `arcana`**：`:CxxAst` では、`kind` と `detail` だけを表示します。`arcana` には、型などの詳しい情報が入りますが、1 行が長いので省きました。（練習問題 2）
- **ほかの拡張**：clangd には、ほかにも、カーソルの下の名前の情報（`textDocument/symbolInfo`）、プリプロセッサーで無効になっている範囲（`#if 0` の中など）、clangd が使っているメモリー（`$/memoryUsage`）などの拡張があります。使い方は、この章と同じです。
- **`textDocument/ast` の範囲の選び方**：範囲を渡したときに、どのノードを根として返すかは clangd が決めます。

## 36.8 試す

`:restart` して、textkit の `src\word_counter.cpp` を開きます。clangd がつながるまで、少し待ちます。

### 動く環境を確かめる

`:checkhealth cxxkit` に `clangd` の行が加わり、`:CxxkitInfo` に「clangd：つながっています」と出ることを確かめます。

### clangd に尋ねて切り替える

1. `<leader>o`（`:CxxSwitch`）を押します。`include\textkit\word_counter.h` が開きます。もう一度押すと、`src\word_counter.cpp` に戻ります。

   見た目はこれまでと同じですが、今度は clangd が答えています。textkit のように、ヘッダーとソースの名前がそろっているプロジェクトでは、どちらの方法でも同じファイルが開きます。clangd が役に立つのは、同じ名前のファイルが別々のフォルダーにあるプロジェクトなどです。clangd は、どちらのファイルが同じ宣言を含むかを、インデックスで確かめられます。

2. clangd を止めて、ファイル名で探す方法に戻ることを確かめます。

   ```vim
   :lsp disable clangd
   ```

   `:CxxkitInfo` で「clangd：つながっていません」と出ることを確かめてから、`<leader>o` を押します。同じように切り替わります。

3. clangd を元に戻します。

   ```vim
   :lsp enable clangd
   ```

   `:lsp enable` は、今のバッファにも clangd をつなぎ直します（`:help :lsp-enable`）。

### AST を見る

1. `word_counter.cpp` で、`add()` の中の `++word_total_;` の行（第20章の 29 行目）に移り、`word_total_` の上にカーソルを置きます。
2. `<leader>ca` を押すと、フローティングウィンドウに AST が表示されます。

   ```
   UnaryOperator ++
     Member word_total_
       CXXThis
   ```

   （形はおおよそです。カーソルの位置によって、根になるノードが変わります。）

   `word_total_` の下に、`CXXThis` というノードがあります。ソースには書いていない `this` です。clangd は、`word_total_` がメンバー変数で、`this->word_total_` のことだと理解しています。

3. `q` で閉じ、同じ位置で `:InspectTree` を実行して、Tree-sitter の構文木と見比べます。

   ```
   (expression_statement
     (update_expression          ++word_total_
       argument: (identifier)))  word_total_
   ```

   （形はおおよそです。）

   Tree-sitter は、1 つのファイルの文字の並びだけを見ているので、`word_total_` がメンバー変数かどうかは知りません。ただの名前（`identifier`）です。そのかわり、ファイルを開いた瞬間から、clangd を待たずに使え、書きかけのコードでも木を作れます。第37章では、この Tree-sitter の木を使って、関数の定義の雛形を作ります。

   `:InspectTree` のウィンドウは、`q` で閉じます。

4. `count()` の `return it == counts_.end() ? 0 : it->second;` の行を `V` で選び、`<leader>ca` を押します。行の範囲を含むノードの木が表示されます。`IntegerLiteral 0` の上に `ImplicitCast` のノードがあれば、`int` の `0` を、戻り値の型の `std::size_t` に変える暗黙の変換です。
5. 表示した木の中で、`Member second` のような行に移って `<CR>` を押します。ウィンドウが閉じ、ソースの `second` の位置にカーソルが移ります。

### Git に記録する

```powershell
cd $env:USERPROFILE\src\cxxkit.nvim
git add .
git commit -m ":CxxSwitch で clangd に尋ね、:CxxAst を加える"
```

## 36.9 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `cxxkit: このバッファには clangd がつながっていません` と出る | clangd がまだ起動していないか、止まっている。`:checkhealth vim.lsp` で確かめる。少し待ってからもう一度試す |
| `cxxkit: この clangd は AST を返せません` と出る | 古い clangd。`clangd --version` で版を確かめ、第20章の手順で新しい LLVM を入れる |
| `:CxxSwitch` が、思っていないファイルを開く | clangd の答えが、プロジェクトの構成に合っていない。`setup()` に `switch_with_clangd = false` を渡すと、ファイル名だけで探す |
| `:CxxSwitch` で、clangd が答えずに、作るファイルの名前を聞いてくる | clangd が対になるファイルを決められず、ファイル名で探しても見つからなかった。clangd を使わないときと同じ動き |
| `cxxkit: この位置には、AST のノードがありません` と出る | 空行やコメントの上で実行した。式や文の上で実行する |
| `<CR>` を押すと「このノードには、ソースの位置がありません」と出る | 暗黙のノード（`CXXThis` や `ImplicitCast` など）には、ソースの範囲が無い。その親の行で `<CR>` を押す |

## まとめ

- プラグインは、`vim.lsp.get_clients()` でクライアントを取り出し、`client:request()` で言語サーバーにリクエストを送れます。結果は、ハンドラー `function(err, result, ctx)` で受け取ります。
- ハンドラーは、Neovim の API を呼べる場所で呼ばれます。
- clangd には、LSP の決まりに無い拡張があります。`textDocument/switchSourceHeader` で対になるファイルを、`textDocument/ast` で AST を尋ねられます。拡張は変わるかもしれないので、結果の形を確かめてから使います。
- LSP の決まりに無い機能は、`client:supports_method()` ではなく、`client.server_capabilities` で確かめます。
- LSP のファイルは URI で表します。`vim.uri.to_fname()` でパスに直します。桁の数え方は `client.offset_encoding` に従います。
- プラグインの機能は、言語サーバーがつながっているかを、`LspAttach` で決めるのではなく、使うときに確かめると、利用者にわかりやすくなります。

次の章では、Tree-sitter のクエリを書いて、ヘッダーの関数の宣言から、ソースに定義の雛形を作る `:CxxDefine` を作ります。

## 練習問題

1. `:CxxSwitch` が clangd の答えを使ったのか、ファイル名で探したのかがわかるように、`:CxxSwitch` の直後に、どちらだったかをメッセージで出すには、どうすればよいでしょうか。
2. `:CxxAst` の各行に、ノードの `role` を表示するには、`M.format_ast()` をどう変えればよいでしょうか。`arcana` を表示するには、どこに出すのがよいでしょうか。
3. AST のフローティングウィンドウでカーソルを動かすたびに、そのノードの範囲を、元のバッファで目立たせるには、どうすればよいでしょうか。（ヒント：第29章の extmark、`CursorMoved`）
4. clangd の `textDocument/symbolInfo` を使って、カーソルの下の名前の USR（clang がつける、名前を一意に表す文字列）を表示する `:CxxSymbol` を作ってください。パラメーターは `textDocument/definition` と同じ形です。
5. `M.switch_source_header()` の中で、`client:request()` が `false` を返したのは、どんなときでしょうか。そのとき `M.switch()` はどう動きますか。

（答えの例：1. `switch.lua` の `M.switch()` の、`on_done` の中の `open(found)` の前に `require("cxxkit.log").info("clangd が答えました")` を、`switch_by_name(path)` を呼ぶところに「ファイル名で探しました」を加える。いつも出すとうるさいので、試し終わったら消すか、設定で切り替えられるようにするとよい／2. `local line = string.rep("  ", depth) .. node.kind` のあとに、`if type(node.role) == "string" then line = line .. " <" .. node.role .. ">" end` のように加える。`arcana` は長いので、行には出さず、`<CR>` とは別のキー（たとえば `K`）で、カーソルの行のノードの `arcana` を `vim.notify()` で表示するとよい。そのためには、`ranges` と同じように、行ごとのノードそのものも覚えておく／3. `ui.float()` が返したバッファに `CursorMoved` の autocmd を作り、カーソルの行の範囲を `vim.lsp.util` の関数か `vim.str_byteindex()` でバイトの桁に直して、元のバッファに `nvim_buf_set_extmark()` で `hl_group = "Visual"` と `end_row`、`end_col` を付けた extmark を置く。前の extmark は、名前空間ごと `nvim_buf_clear_namespace()` で消してから置く。フローティングウィンドウを閉じたら（`BufWipeout`）消す／4. `client:request("textDocument/symbolInfo", vim.lsp.util.make_position_params(0, client.offset_encoding), function(err, result) ... end, 0)`。結果は、`name`、`containerName`、`usr` などを持つテーブル。clangd の説明では 1 つのテーブルだが、リストで返ってくることもあるので、`local info = result[1] or result` のように両方に備え、`type(info) == "table"` を確かめてから `info.usr` を `require("cxxkit.log").info()` で表示する／5. クライアントがすでに止まっているとき（`:help Client:request()` の「`false` なら、いつも `false`」）。`asked` が `false` になるので、`M.switch()` はすぐにファイル名で探す。`on_done` は呼ばれないので、二度開くことはない）

## 参照した情報源

- `:help lsp-handler`、`:help vim.lsp.get_clients()`、`:help Client:request()`（戻り値と、止まったクライアントでは `false` になること）、`:help Client:supports_method()`（LSP の決まりに無いメソッドには `true` を返すこと）、`:help vim.lsp.Client`、`:help vim.lsp.util.make_text_document_params()`、`:help vim.lsp.util.make_range_params()`、`:help vim.lsp.util.make_position_params()`、`:help vim.lsp.util.show_document()`、`:help LspAttach`、`:help LspDetach`、`:help :lsp-enable`、`:help :lsp-disable`
- `:help vim.uri.to_fname()`、`:help deprecated`（`vim.uri_to_fname()` が `vim.uri.to_fname()` に変わったこと）、`:help vim.NIL`
- `:help nvim_create_user_command()`、`:help :command-range`、`:help nvim_buf_get_changedtick()`、`:help vim.iter()`
- Neovim v0.13.0 のソース `runtime/lua/vim/lsp/rpc.lua`（ハンドラーを `vim.schedule_wrap()` で包んで呼ぶこと）、`runtime/lua/vim/lsp/client.lua`（`Client:request()` と `Client:supports_method()` のしくみ）
- clangd のドキュメント「Protocol extensions」（https://clangd.llvm.org/extensions ）の「Switch between source/header」と「AST」（パラメーター、結果の形、`astProvider`、拡張は変わりうるので立ち直れるようにすること）、「Symbol info request」
