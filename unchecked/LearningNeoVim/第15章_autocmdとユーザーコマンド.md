# 第15章 autocmd とユーザーコマンド

> **この章のねらい**：「ファイルを保存する前に」「挿入モードを抜けたら」のように、何かが起きたときに自動で処理を実行する autocmd（オートコマンド）と、自分で Ex コマンドを作るユーザーコマンドを身につけます。保存時に行末の空白を消す設定と、textkit に新しいクラスのファイルを作る `:CppNewClass` コマンドを作ります。

第14章までの設定は、「起動したときに 1 回だけ実行される」ものでした。この章では、Neovim の中で何かが起きるたびに実行される処理を書きます。ここからが、エディターを自分の道具として育てる段階です。

## 15.1 autocmd とは

Neovim は、ファイルを開いた、保存する直前だ、挿入モードを抜けた、といった出来事（イベント）が起きるたびに、それを知らせてくれます。autocmd は、「このイベントが起きたら、この処理を実行する」という登録です。C++ でいえば、イベントに対してコールバック関数を登録するのと同じ考え方です。

よく使うイベントを挙げます。一覧は `:help autocmd-events` にあります。

| イベント | 起きるとき |
|---|---|
| `BufReadPost` | ファイルを読み込んだあと |
| `BufWritePre` | バッファをファイルに保存する直前 |
| `FileType` | `filetype` オプションが設定されたとき（`cpp`、`help` など） |
| `InsertEnter`、`InsertLeave` | 挿入モードに入ったとき、抜けたとき |
| `TextYankPost` | ヤンクや削除をした直後 |
| `VimEnter` | 起動が終わったとき |

Lua では、`vim.api.nvim_create_autocmd()` で登録します。最初の例として、ヤンクした範囲を一瞬だけ光らせる autocmd を作ります。どこをヤンクしたのかが目で分かるので、`yi{` や `y3j` の結果を確かめやすくなります。

`init.lua` の最後に、次の 7 行を足してください。

```lua
-- ヤンクした範囲を一瞬だけ光らせる
vim.api.nvim_create_autocmd("TextYankPost", {
  desc = "ヤンクした範囲を光らせる",
  callback = function()
    vim.hl.hl_op()
  end,
})
```

`:w` で保存して `:restart` し、適当な行で `yy` を押してください。その行が一瞬だけ色付きで表示されます。

`nvim_create_autocmd()` の 1 つ目の引数がイベント名、2 つ目が設定のテーブルです。主なキーは次のとおりです。

| キー | 意味 |
|---|---|
| `callback` | イベントが起きたときに呼ばれる Lua の関数 |
| `command` | 関数の代わりに実行する Ex コマンドの文字列（`callback` とどちらか一方） |
| `pattern` | 対象を絞り込むパターン。ファイルのイベントならファイル名、`FileType` なら filetype の名前。省略すると `*`（すべて） |
| `buf` | 特定のバッファだけに登録する（`pattern` とは同時に使えない） |
| `group` | 所属させるグループ（15.2 節） |
| `desc` | 説明。一覧を表示したときに出る |
| `once` | `true` にすると、1 回実行したら登録を消す |

`vim.hl.hl_op()` は Neovim に入っている関数で、`TextYankPost` の中で呼ぶと、ヤンクした範囲を光らせます。光る時間は既定で 150 ミリ秒です。`vim.hl.hl_op({ timeout = 300 })` のように、長さを変えられます。0.13 で加わった、貼り付けの直後に起きる `TextPutPost` でも使えるので、イベント名を `{ "TextYankPost", "TextPutPost" }` のようにテーブルにすると、貼り付けた範囲も光ります。

> 0.12 までは、同じ働きの関数が `vim.hl.on_yank()` という名前でした。0.13 でもまだ動きますが、非推奨になったので、本書では `vim.hl.hl_op()` を使います。

`callback` の関数は、引数を 1 つ受け取ります。イベントの情報が入ったテーブルです。

| キー | 中身 |
|---|---|
| `buf` | イベントが起きたバッファの番号 |
| `event` | イベントの名前 |
| `file` | ファイル名 |
| `match` | パターンに一致したもの。`FileType` なら filetype の名前 |
| `id` | この autocmd の番号 |

中身を見てみましょう。一時的に次のように書き換えて `:restart` し、`yy` を押すと、`:messages` にテーブルの中身が残ります。確かめたら元に戻してください。

```lua
  callback = function(ev)
    vim.print(ev)
    vim.hl.hl_op()
  end,
```

## 15.2 二重登録と augroup

第12章で、`:source` で設定を読み込み直すと autocmd が二重に登録される、と書きました。実際に確かめます。

`init.lua` を開いたまま `:source %` を 2 回実行してから、次のコマンドで `TextYankPost` の autocmd の一覧を表示してください。

```
:autocmd TextYankPost
```

次のように、同じ autocmd が 3 つ並びます（起動時の 1 回と、`:source` の 2 回の分です）。

```
--- Autocommands ---
TextYankPost
    *         <Lua 61: ~\AppData\Local\nvim\init.lua:68> [ヤンクした範囲を光らせる]
              <Lua 95: ~\AppData\Local\nvim\init.lua:68> [ヤンクした範囲を光らせる]
              <Lua 129: ~\AppData\Local\nvim\init.lua:68> [ヤンクした範囲を光らせる]
```

`<Lua 61: ...>` の数字と行番号は、環境によって違います。`[ ]` の中が `desc` に書いた説明です。

このままでは、ヤンクするたびに同じ処理が 3 回実行されます。光らせるだけなら害はありませんが、ファイルを書き換える autocmd が二重に動くと困ります。

これを防ぐのが augroup（autocmd のグループ）です。autocmd をグループにまとめておき、登録する前にグループの中身を空にします。`nvim_create_augroup()` は、既定で同じ名前のグループの中身を消してから作り直す（`clear = true`）ので、設定ファイルを何度読み込んでも、登録は 1 つずつになります。

`init.lua` の autocmd の部分を、次のように書き換えます。

```lua
-- 自分の autocmd をまとめるグループ。読み込み直すたびに中身を空にする
local group = vim.api.nvim_create_augroup("my.config", { clear = true })

-- ヤンクした範囲を一瞬だけ光らせる
vim.api.nvim_create_autocmd("TextYankPost", {
  group = group,
  desc = "ヤンクした範囲を光らせる",
  callback = function()
    vim.hl.hl_op()
  end,
})
```

`:restart` してから `:source %` を何回か実行し、もう一度 `:autocmd TextYankPost` を見てください。今度は、グループ名の付いた 1 行だけになります。

```
--- Autocommands ---
my.config  TextYankPost
    *         <Lua 150: ~\AppData\Local\nvim\init.lua:71> [ヤンクした範囲を光らせる]
```

グループの名前は自由です。本書では `my.config` にしました。Neovim 自身のグループは `nvim.` で始まる名前（`nvim.terminal` など）を使っているので、それと重ならない名前にしておきます。`:autocmd my.config` のようにグループ名を指定すると、そのグループの autocmd だけを一覧できます。

この章から先の autocmd は、すべてこのグループに入れます。グループに入れておけば、`init.lua` を `:source %` で読み込み直しても autocmd は増えません。ただし、第12章で書いたとおり、設定を消したときに元に戻るのは `:restart` だけです。迷ったら `:restart` を使う、という方針は変わりません。

## 15.3 保存するときに行末の空白を消す

第14章で `list` をオンにしたので、行末の空白が `-` で見えるようになりました。見えるようになると、消したくなります。保存する直前（`BufWritePre`）に、行末の空白をまとめて消す autocmd を作ります。

```lua
-- 保存する直前に、行末の空白を消す
vim.api.nvim_create_autocmd("BufWritePre", {
  group = group,
  pattern = { "*.h", "*.hpp", "*.cpp", "*.lua", "CMakeLists.txt", "*.cmake" },
  desc = "行末の空白を消す",
  callback = function()
    local view = vim.fn.winsaveview()
    vim.cmd([[silent keepjumps keeppatterns %s/\s\+$//e]])
    vim.fn.winrestview(view)
  end,
})
```

中心は、第6章で学んだ置換の `:%s/\s\+$//e` です。`\s\+$` は「行末に続く 1 つ以上の空白」、置き換え後は空です。最後の `e` は、一致する場所が無くてもエラーを出さないフラグです。空白の無いファイルを保存するたびにエラーが出ては困るので、付けておきます。

そのほかの部分は、置換の副作用を消すためのものです。

| 書き方 | 役目 |
|---|---|
| `vim.fn.winsaveview()`、`vim.fn.winrestview(view)` | `:s` は置換した最後の行にカーソルを動かす。保存の前にカーソルと画面の位置を覚えておき、置換のあとで元に戻す |
| `keeppatterns` | 置換に使ったパターンを、検索の履歴と「最後に検索したパターン」に残さない。保存したあとも、`n` で前の検索を続けられる |
| `keepjumps` | ジャンプリスト（第11章）に置換の分を記録しない |
| `silent` | 置換した件数のメッセージを出さない |

`[[` と `]]` で囲んだ文字列は、Lua の長い文字列です。中の `\` がエスケープとして扱われないので、Vim の正規表現をそのまま書けます。普通の文字列で書くと `"%s/\\s\\+$//e"` のように `\` を重ねる必要があります。

`pattern` には、ファイル名のパターンを並べました。`/` を含まないパターンは、フォルダーを除いたファイル名だけで照合されるので、`*.cpp` はどのフォルダーの `.cpp` にも一致します。すべてのファイル（`*`）にしなかった理由は、練習問題で考えます。

`:restart` して、確かめましょう。textkit の `src/word_counter.cpp` を開き、適当な行の末尾で `A` を押して空白を 3 つ打ち、`<Esc>` で戻ります。行末に `---` と表示されます。この状態で `:w` を押すと、`-` が消えます。保存されたファイルにも、空白は残っていません。

> **コラム：プロジェクトの規則にするなら .editorconfig**
>
> 実は、Neovim に入っている EditorConfig の機能（第3章、第12章）には、同じ処理が用意されています。`.editorconfig` に `trim_trailing_whitespace = true` と書くと、Neovim はそのプロジェクトのファイルに、この節とほぼ同じ `BufWritePre` の autocmd を登録します（Neovim の `runtime/lua/editorconfig.lua` を開くと、`winsaveview()` と `keeppatterns %s/\s\+$//e` が書かれているのが分かります）。
>
> 使い分けの目安はこうです。チームで決めた規則なら `.editorconfig` に書きます。ほかのエディターを使う人にも同じ規則が効くからです。自分の好みとしてどのプロジェクトでも消したいなら、この節のように `init.lua` に書きます。本書の textkit の `.editorconfig` に `trim_trailing_whitespace` を入れていないのは、この節で autocmd を作るためです。

## 15.4 FileType：ファイルの種類ごとに設定する

`FileType` は、バッファの filetype が決まったときに起きるイベントです。`pattern` には、ファイル名ではなく filetype の名前（`cpp`、`help`、`qf` など）を書きます。

ここでは、ヘルプのウィンドウと quickfix のウィンドウを、`q` で閉じられるようにします。どちらも、読み終えたらすぐ閉じたいウィンドウです。`:checkhealth` のバッファには、Neovim が最初から同じ割り当てを用意しています。

```lua
-- ヘルプと quickfix のウィンドウを q で閉じる
vim.api.nvim_create_autocmd("FileType", {
  group = group,
  pattern = { "help", "qf" },
  desc = "q でウィンドウを閉じる",
  callback = function(ev)
    vim.keymap.set("n", "q", "<Cmd>close<CR>", { buf = ev.buf, desc = "ウィンドウを閉じる" })
  end,
})
```

`vim.keymap.set()` の `buf = ev.buf` で、キーマップをそのバッファだけに作っています（バッファローカルのキーマップ）。`ev.buf` は、15.1 節のイベントの情報に入っていたバッファの番号です。こうしておけば、C++ のファイルでは `q` は今までどおりマクロの記録（第7章）に使えます。ヘルプと quickfix のウィンドウでは、代わりにマクロを記録できなくなりますが、困ることはまず無いでしょう。

`:restart` して、`:help autocmd` を開いて `q` を押してください。ヘルプのウィンドウが閉じます。`:copen` で開いた quickfix のウィンドウでも同じです。

### after/ftplugin と FileType の autocmd

第12章と第14章では、C++ のバッファだけの設定を `after/ftplugin/cpp.lua` に書きました。`FileType` の autocmd でも、同じことができます。

```lua
vim.api.nvim_create_autocmd("FileType", {
  group = group,
  pattern = "cpp",
  callback = function()
    vim.opt_local.formatoptions:remove("o")
  end,
})
```

どちらも、Neovim 自身の ftplugin より後に実行されます。after/ftplugin は第12章で見たとおり `runtimepath` の後ろのほうにあるからです。autocmd のほうは、起動の手順の中で Neovim の ftplugin の仕組みが先に用意され（`:help startup` の 7 番目）、`init.lua` はその後に読み込まれる（8 番目）ので、同じ `FileType` のイベントでは Neovim の ftplugin が先、自分の autocmd が後に実行されます。

本書では、filetype ごとの設定が何行もあるものは `after/ftplugin/` のファイルに、ヘルプと quickfix の `q` のように複数の filetype にまたがる短いものは autocmd に書く、と使い分けます。ファイルを開けばその filetype の設定がすべて見える、というほうを優先しています。

## 15.5 挿入モードを抜けたら IME をオフにする

第3章で、IME をオンのままノーマルモードに戻ると、`dd` などのコマンドが IME に吸い込まれる、と書きました。挿入モードを抜けたとき（`InsertLeave`）に、IME を自動でオフにします。

ターミナルで動く Neovim には、IME を操作する機能がありません。そこで、IME を切り替える小さな外部のプログラムを、autocmd から実行します。ここでは zenhan を使います。Windows の API で IME をオン・オフするコマンドで、`zenhan 0` でオフ、`zenhan 1` でオンにします。

1. GitHub の iuchim/zenhan のリリースのページから、`zenhan.zip` をダウンロードします。
2. 展開して出てくる `zenhan.exe`（64 ビット用と 32 ビット用に分かれていれば 64 ビット用）を、`C:\Users\<ユーザー名>\bin` に置きます。フォルダーが無ければ作ってください。

署名の無い実行ファイルなので、初めて実行するときに Windows が警告を出すことがあります。

`init.lua` に、次を足します。

```lua
-- 挿入モードを抜けたら IME をオフにする（zenhan.exe がある場合だけ）
local zenhan = vim.fn.expand("~/bin/zenhan.exe")
if vim.fn.executable(zenhan) == 1 then
  vim.api.nvim_create_autocmd("InsertLeave", {
    group = group,
    desc = "IME をオフにする",
    callback = function()
      vim.system({ zenhan, "0" })
    end,
  })
end
```

`vim.fn.executable()` で、`zenhan.exe` が置いてあるかを確かめてから登録しています。置いていないパソコンでこの設定を読み込んでも、エラーにはなりません。`vim.fn.expand("~/bin/zenhan.exe")` は、`~` をホームフォルダーに置き換えます。

`vim.system()` は、外部のプログラムを実行する関数です。`{ zenhan, "0" }` のように、プログラムと引数をテーブルで渡します。終わるのを待たずに次へ進む（非同期で実行する）ので、`<Esc>` を押したときに Neovim が引っかかることはありません。外部のプログラムの実行は、第30章で詳しく扱います。

`:restart` して、挿入モードで IME をオンにして日本語を打ち、`<Esc>` を押してください。IME の表示が「A」（英数）に戻れば成功です。

注意が 2 つあります。

- `<C-c>` で挿入モードを抜けたときは、`InsertLeave` が起きません（`:help InsertLeave`）。IME をオフにしたいなら、`<Esc>` で抜けてください。
- IME の種類やターミナルの組み合わせによっては、zenhan で切り替えられないことがあります。うまくいかないときは、この autocmd を消してください。第18章でプラグインマネージャーを入れたあとなら、IME を切り替えるプラグイン（im-switch.nvim など）を試す方法もあります。

## 15.6 ユーザーコマンドを作る

ここからは、自分で Ex コマンドを作ります。Vim では、ユーザーが作るコマンドの名前は大文字で始める決まりです。小文字で始まる名前は、Neovim 自身のコマンドのためにとってあります。

Lua では、`vim.api.nvim_create_user_command()` で作ります。引数は、コマンドの名前、実行する処理、設定のテーブルの 3 つです。設定が無くても、3 つ目に空のテーブル `{}` を渡します。

まずは小さな例です。今のバッファのファイル名を表示するコマンドを作ります。

```lua
vim.api.nvim_create_user_command("ShowPath", function()
  print(vim.fn.expand("%:p"))
end, { desc = "今のファイルのフルパスを表示する" })
```

`:ShowPath` を実行すると、ファイルのフルパスが表示されます。`%:p` は第5章で使ったファイル名の修飾子です。

作ったコマンドは、`:command` で一覧できます。`:command ShowPath` のように名前を付けると、そのコマンドだけを表示します。`:verbose command ShowPath` にすると、どのファイルの何行目で作られたかも表示されます。

### 引数を受け取る

処理の関数は、引数を 1 つ受け取ります。コマンドの実行のされ方が入ったテーブルです。よく使うのは次のキーです。

| キー | 中身 |
|---|---|
| `args` | 引数の文字列そのまま |
| `fargs` | 引数を空白で区切ったテーブル |
| `bang` | `:ShowPath!` のように `!` を付けて実行されたら `true` |
| `line1`、`line2`、`range` | 範囲を受け取るコマンド（`range = true`）で、範囲の最初と最後の行 |

引数をいくつ受け取るかは、設定のテーブルの `nargs` で決めます。

| `nargs` | 引数の数 |
|---|---|
| 省略、`0` | 受け取らない（渡すとエラー） |
| `1` | ちょうど 1 つ（空白を含めて 1 つの引数になる） |
| `"?"` | 0 か 1 つ |
| `"*"` | いくつでも |
| `"+"` | 1 つ以上 |

## 15.7 :CppNewClass を作る

textkit に新しいクラスを足すときは、毎回同じ作業をしています。`include/textkit/` にヘッダーを作って `#pragma once` と `namespace textkit` を書き、`src/` にソースを作ってヘッダーを `#include` し、そこにも `namespace textkit` を書きます。この決まった作業を、`:CppNewClass` というコマンドにします。

使い方は次のようにします。

```
:CppNewClass line_reader
:CppNewClass line_reader --header-only
```

1 つ目は、`include/textkit/line_reader.h` と `src/line_reader.cpp` を作ります。2 つ目は、ヘッダーだけを作ります（テンプレートのように、ヘッダーだけで完結するクラス用です）。

`init.lua` に、次を足します。少し長いですが、上から順に読めば分かるように書いてあります。

```lua
-- textkit に新しいクラスのヘッダーとソースを作る
vim.api.nvim_create_user_command("CppNewClass", function(opts)
  local name = opts.fargs[1]
  local header_only = opts.fargs[2] == "--header-only"

  -- 入力を確かめる
  if not name:match("^[%a_][%w_]*$") then
    vim.notify("クラス名に使えない文字があります: " .. name, vim.log.levels.ERROR)
    return
  end
  if vim.fn.isdirectory("include/textkit") == 0 then
    vim.notify("textkit のフォルダーで実行してください", vim.log.levels.ERROR)
    return
  end
  local header = "include/textkit/" .. name .. ".h"
  local source = "src/" .. name .. ".cpp"
  if vim.fn.filereadable(header) == 1 or vim.fn.filereadable(source) == 1 then
    vim.notify(name .. " のファイルはもうあります", vim.log.levels.ERROR)
    return
  end

  -- ヘッダーを作って開く
  local lines = { "#pragma once", "", "namespace textkit {", "", "class " .. name .. " {", "public:" }
  if not header_only then
    table.insert(lines, "    " .. name .. "();")
  end
  vim.list_extend(lines, { "};", "", "} // namespace textkit" })
  vim.fn.writefile(lines, header)
  vim.cmd.edit(header)

  if header_only then
    return
  end

  -- ソースを作って、右のウィンドウに開く
  vim.fn.writefile({
    '#include "textkit/' .. name .. '.h"',
    "",
    "namespace textkit {",
    "",
    name .. "::" .. name .. "() = default;",
    "",
    "} // namespace textkit",
  }, source)
  vim.cmd.vsplit(source)
  vim.notify(source .. " を CMakeLists.txt の add_library に足してください")
end, {
  nargs = "+",
  desc = "textkit に新しいクラスのヘッダーとソースを作る",
})
```

使っている関数を説明します。`vim.fn.` で始まるものは、Vimscript の関数を Lua から呼んでいます。この仕組みは第16章で詳しく扱います。

| 関数 | 役目 |
|---|---|
| `name:match("^[%a_][%w_]*$")` | クラス名が「英字か `_` で始まり、英数字と `_` だけでできている」かを確かめる（Lua のパターン、第13章） |
| `vim.notify(メッセージ, レベル)` | メッセージを表示する。`vim.log.levels.ERROR` を付けるとエラーの色で表示される |
| `vim.fn.isdirectory(パス)` | フォルダーがあれば 1、無ければ 0 を返す |
| `vim.fn.filereadable(パス)` | 読めるファイルがあれば 1、無ければ 0 を返す |
| `vim.list_extend(t1, t2)` | テーブル `t1` の後ろに `t2` の要素を足す |
| `vim.fn.writefile(行のテーブル, パス)` | 行のテーブルをファイルに書き出す |
| `vim.cmd.edit(パス)`、`vim.cmd.vsplit(パス)` | `:edit` と `:vsplit` を実行する |

Lua では、0 も真です（第13章）。`vim.fn.isdirectory()` のような Vimscript の関数は、真偽を 1 と 0 で返すので、`if vim.fn.isdirectory(...) then` と書くと、フォルダーが無くても（0 が返っても）真になってしまいます。必ず `== 1` や `== 0` と比べてください。C++ の感覚で書くと間違えやすいところです。

パスは、`include/textkit` のように textkit のフォルダーからの相対パスで書いています。これは、textkit のフォルダーで `nvim` を起動していることが前提です。そうでないときは、`isdirectory()` の確認で止まるようにしてあります。

確かめましょう。`:restart` して、textkit のフォルダーで次を実行します。

```
:CppNewClass line_reader
```

左に `include/textkit/line_reader.h`、右に `src/line_reader.cpp` が開きます（第14章で `splitright` をオンにしたので、新しいウィンドウは右に開きます）。ヘッダーは次のようになっています。

```cpp
#pragma once

namespace textkit {

class line_reader {
public:
    line_reader();
};

} // namespace textkit
```

もう一度 `:CppNewClass line_reader` を実行すると、「line_reader のファイルはもうあります」と表示され、何も上書きされません。`:CppNewClass 2nd` のように数字で始まる名前を渡すと、エラーになります。

試し終わったら、作った 2 つのファイルを消しておきます。`:qa` で Neovim を終了し、PowerShell で次を実行してから、もう一度 `nvim` を起動してください。textkit は、第14章の終わりの状態に戻ります。

```powershell
Remove-Item include\textkit\line_reader.h, src\line_reader.cpp
```

### 引数を補完する

`:CppNewClass line_reader --` まで打ったところで `<Tab>` を押したら、`--header-only` と補完してほしいところです。設定のテーブルに `complete` を足すと、引数の補完の候補を決められます。

`complete` には、`"file"`（ファイル名）や `"buffer"`（バッファ名）のような決まった種類の名前を書けます（一覧は `:help :command-complete`）。それに当てはまらないときは、Lua の関数を書きます。関数は、補完中の語、コマンド行全体、カーソルの位置の 3 つを受け取り、候補のテーブルを返します。

設定のテーブルの `desc = ...` の行の下に、次を足します。

```lua
  complete = function(arglead, cmdline)
    -- 2 つ目の引数を打っているときだけ、オプションを候補に出す
    local words = vim.split(cmdline, "%s+")
    if #words == 3 and vim.startswith("--header-only", arglead) then
      return { "--header-only" }
    end
    return {}
  end,
```

`cmdline` には、`CppNewClass line_reader --` のように、コマンド行の文字列がそのまま入ります。空白で区切って 3 つ目の語を打っているときが、2 つ目の引数を打っているときです。`arglead` は、補完しようとしている語の打ちかけの部分（ここでは `--`）です。

候補が打ちかけの部分に合っているかは、関数の中で確かめる必要があります。Lua の関数が返した候補は、Neovim がそのまま候補として使うからです。そのため、`vim.startswith("--header-only", arglead)`（`--header-only` が `arglead` で始まっているか）を確かめてから返しています。

`:restart` して、`:CppNewClass line_reader --` まで打って `<Tab>` を押してください。`--header-only` に補完されます。

## 15.8 ここまでの設定

この章で `init.lua` の最後に足した部分は、次のとおりです。第14章までの部分はそのままです。

```lua
-- 自分の autocmd をまとめるグループ。読み込み直すたびに中身を空にする
local group = vim.api.nvim_create_augroup("my.config", { clear = true })

-- ヤンクした範囲を一瞬だけ光らせる
vim.api.nvim_create_autocmd("TextYankPost", {
  group = group,
  desc = "ヤンクした範囲を光らせる",
  callback = function()
    vim.hl.hl_op()
  end,
})

-- 保存する直前に、行末の空白を消す
vim.api.nvim_create_autocmd("BufWritePre", {
  group = group,
  pattern = { "*.h", "*.hpp", "*.cpp", "*.lua", "CMakeLists.txt", "*.cmake" },
  desc = "行末の空白を消す",
  callback = function()
    local view = vim.fn.winsaveview()
    vim.cmd([[silent keepjumps keeppatterns %s/\s\+$//e]])
    vim.fn.winrestview(view)
  end,
})

-- ヘルプと quickfix のウィンドウを q で閉じる
vim.api.nvim_create_autocmd("FileType", {
  group = group,
  pattern = { "help", "qf" },
  desc = "q でウィンドウを閉じる",
  callback = function(ev)
    vim.keymap.set("n", "q", "<Cmd>close<CR>", { buf = ev.buf, desc = "ウィンドウを閉じる" })
  end,
})

-- 挿入モードを抜けたら IME をオフにする（zenhan.exe がある場合だけ）
local zenhan = vim.fn.expand("~/bin/zenhan.exe")
if vim.fn.executable(zenhan) == 1 then
  vim.api.nvim_create_autocmd("InsertLeave", {
    group = group,
    desc = "IME をオフにする",
    callback = function()
      vim.system({ zenhan, "0" })
    end,
  })
end

-- textkit に新しいクラスのヘッダーとソースを作る
vim.api.nvim_create_user_command("CppNewClass", function(opts)
  -- （15.7 節のとおり。長いので省略）
end, {
  nargs = "+",
  desc = "textkit に新しいクラスのヘッダーとソースを作る",
  complete = function(arglead, cmdline)
    local words = vim.split(cmdline, "%s+")
    if #words == 3 and vim.startswith("--header-only", arglead) then
      return { "--header-only" }
    end
    return {}
  end,
})
```

15.6 節の `:ShowPath` は練習用なので、残しても消しても構いません。`init.lua` は 150 行を超えました。第17章で、役割ごとのファイルに分けます。

## まとめ

- autocmd は「このイベントが起きたら、この処理を実行する」という登録です。`vim.api.nvim_create_autocmd(イベント, { callback = 関数, ... })` で作ります。
- `callback` の関数は、`buf`、`match` などのイベントの情報が入ったテーブルを受け取ります。
- autocmd は必ずグループに入れます。`vim.api.nvim_create_augroup(名前, { clear = true })` で作ったグループに入れておけば、設定を読み込み直しても二重に登録されません。`:autocmd グループ名` で一覧できます。
- `BufWritePre` で、保存の直前に行末の空白を消しました。`winsaveview()` と `keeppatterns` で、置換の副作用を消しています。チームの規則にするなら、`.editorconfig` の `trim_trailing_whitespace` を使います。
- `FileType` の autocmd とバッファローカルのキーマップ（`buf = ev.buf`）で、ヘルプと quickfix のウィンドウを `q` で閉じられるようにしました。
- `InsertLeave` と外部のプログラム（zenhan）で、挿入モードを抜けたら IME をオフにしました。
- ユーザーコマンドは `vim.api.nvim_create_user_command(名前, 関数, 設定)` で作ります。名前は大文字で始めます。引数は `nargs` で数を決め、関数の中で `opts.fargs` から取り出します。`complete` で補完の候補を決められます。
- Vimscript の関数（`vim.fn.`）は真偽を 1 と 0 で返します。Lua では 0 も真なので、`== 1` と比べます。

## 練習問題

1. `:autocmd my.config` を実行して、この章で作った autocmd の一覧を表示してください。いくつ表示されますか。
2. 挿入モードの間だけ、カーソルのある行の強調表示（`cursorline`）を消す autocmd を作ってください（ヒント：`InsertEnter` と `InsertLeave`）。
3. 行末の空白を、保存とは関係なく今すぐ消す `:TrimWhitespace` コマンドを作ってください。15.3 節の autocmd と同じ処理を 2 回書かずに済むようにしてください。
4. `:CppNewClass!` のように `!` を付けたら、ファイルがもうあっても上書きするようにしてください。
5. 15.3 節の `BufWritePre` の `pattern` を `*`（すべてのファイル）にしなかったのは、なぜでしょうか。行末の空白に意味があるファイルの種類を考えてください。

（答えの例：1. `zenhan.exe` を置いていれば `TextYankPost`、`BufWritePre`、`FileType`、`InsertLeave` の 4 つ、置いていなければ `InsertLeave` を除く 3 つ。`BufWritePre` はパターンごとに 1 行ずつ表示される／2. `vim.api.nvim_create_autocmd("InsertEnter", { group = group, callback = function() vim.wo.cursorline = false end })` と、`InsertLeave` で `vim.wo.cursorline = true` にするものの 2 つ。`cursorline` はウィンドウローカルのオプションなので `vim.wo` を使う／3. `local function trim_whitespace() ... end` として 15.3 節の 3 行を関数にし、autocmd の `callback = trim_whitespace` と、`vim.api.nvim_create_user_command("TrimWhitespace", trim_whitespace, { desc = "行末の空白を消す" })` の両方から使う。関数は、autocmd とコマンドより前に定義する／4. 設定のテーブルに `bang = true` を足し、「もうあります」の `if` の条件を `not opts.bang and (...)` にする。`vim.fn.writefile()` は、ファイルがあれば上書きする／5. Markdown では、行末の 2 つの空白が改行の意味を持つ。差分のファイル（`.diff`、`.patch`）では、行末の空白を消すと差分が当てられなくなることがある。Neovim の EditorConfig の説明にも、`[*.{diff,md}]` で `trim_trailing_whitespace = false` にする例が載っている）

## 参照した情報源

- `:help autocommand`、`:help autocmd-events`、`:help autocmd-pattern`、`:help autocmd-list`、`:help autocmd-groups`、`:help autocmd-buflocal`、`:help autocmd-once`（autocmd の仕組み、イベント、パターン、一覧、グループ）
- `:help BufWritePre`、`:help FileType`、`:help InsertLeave`（`<C-c>` では起きないこと）、`:help TextYankPost`
- `:help nvim_create_autocmd()`、`:help event-args`、`:help nvim_create_augroup()`（`clear` の既定値が `true` であること）、`:help lua-guide-autocommands`
- Neovim v0.13.0 のソースの `src/nvim/autocmd.c` と `src/nvim/lua/executor.c`（`:autocmd` の一覧の表示形式。Lua の関数は `<Lua 番号: ファイル:行>`、`desc` は `[ ]` で表示されること）
- Neovim v0.13.0 のソースの `runtime/lua/vim/_core/defaults.lua`（Neovim 自身の augroup の名前が `nvim.` で始まること）と `runtime/lua/vim/health.lua`（`:checkhealth` のバッファの `q`）
- `:help vim.hl.hl_op()`（既定の色と時間）、`:help TextPutPost`、`:help deprecated`（`vim.hl.on_yank()` が非推奨になったこと）
- `:help :keeppatterns`、`:help :keepjumps`、`:help winsaveview()`、`:help winrestview()`、`:help :s_flags`
- `:help editorconfig`、Neovim v0.13.0 のソースの `runtime/lua/editorconfig.lua`（`trim_trailing_whitespace` の実装と、`.diff` と `.md` を除外する例）
- `:help startup`（ftplugin の仕組みが用意される 7 番目と、ユーザーの設定が読み込まれる 8 番目の順序）
- `:help vim.system()`、`:help executable()`、`:help expand()`
- zenhan の README と、作者による Qiita の記事（`zenhan.exe 0` で IME をオフにする使い方）。im-switch.nvim の README（Windows の IME を切り替えるプラグイン）
- `:help user-commands`、`:help :command-nargs`、`:help :command-complete`、`:help :command-completion-customlist`（Lua の関数が返す候補は自分で絞り込むこと）、`:help :command-bang`、`:help :command-verbose`
- `:help nvim_create_user_command()`、`:help lua-guide-commands-create`
- `:help vim.notify()`、`:help vim.log.levels`、`:help isdirectory()`、`:help filereadable()`、`:help writefile()`、`:help vim.list_extend()`、`:help vim.split()`、`:help vim.startswith()`
