# 第33章 CMakeプリセットとビルド

> **この章のねらい**：cxxkit.nvim に、CMake のプリセットを一覧から選ぶ `:CxxPreset` と、選んだプリセットで裏でビルドする `:CxxBuild` を加えます。`CMakePresets.json` を `vim.json` で読み、`vim.ui.select()` で選ばせ、`cmake` を `vim.system()` で動かし、出てきた行をそのつど quickfix リストに入れます。「選ぶ、configure する、ビルドする」と続けて待つ処理は、第30章で紹介した `vim.async` で、上から順に書きます。

第23章では、`:make` で CMake のビルドを動かし、エラーを quickfix リストに読み込みました。これで十分に使えますが、困ることが 2 つありました。

1 つは、ビルドの間 Neovim が止まることです。`:make` はビルドが終わるまで戻ってこないので、その間はファイルを読むこともできません。textkit のような小さなプロジェクトなら一瞬ですが、大きなプロジェクトでは何分も待つことになります。

もう 1 つは、プリセットが `makeprg` に書き込まれていることです。`release` でビルドしたいときは、`makeprg` を打ち直す必要がありました（第23章の練習問題 3、5）。

この章では、この 2 つを cxxkit.nvim で解決します。

## 33.1 何を作るか

作るものは次のとおりです。

| コマンド | すること |
|---|---|
| `:CxxPreset` | `CMakePresets.json` のビルドのプリセットを一覧から選び、そのプリセットで configure をする。選んだプリセットは、プロジェクトごとに覚える |
| `:CxxBuild` | 変更したファイルを保存し、選んであるプリセットで、裏でビルドする。まだ選んでいなければ、先に `:CxxPreset` と同じことをする |
| `:CxxBuildStop` | 動いている configure かビルドを止める |

ビルドの出力は、出てくるそばから新しい quickfix リストに入れます。ビルドの途中でも `:copen` で様子を見られ、終わったらエラーの場所へ `]q` で移れます。

第32章の設計メモに沿って、モジュールを 2 つに分けます。

- **`lua\cxxkit\presets.lua`**：プリセットのファイルを読み解きます。文字列を受け取ってテーブルを返す関数だけで作り、画面には触れません（第38章でテストします）。
- **`lua\cxxkit\build.lua`**：`cmake` を動かし、quickfix リストに入れます。

3 つのコマンドは、プロジェクト全体にかかわるので、`ftplugin\c.lua` ではなく `plugin\cxxkit.lua` で作ります。`CMakeLists.txt` を編集しているときにも、ビルドしたいからです。

## 33.2 CMakePresets.json を読む

### vim.json.decode

Neovim には、JSON を読み書きする `vim.json` が付いています（`:help vim.json`）。`vim.json.decode()` に JSON の文字列を渡すと、Lua のテーブルが返ります。

```vim
:lua =vim.json.decode('{ "name": "debug", "hidden": true, "inherits": ["base"] }')
```

```
{
  hidden = true,
  inherits = { "base" },
  name = "debug"
}
```

JSON のオブジェクトは Lua の辞書のテーブルに、配列はリストのテーブルになります。気をつけたいのは `null` です。何も指定しないと、`null` は `vim.NIL` という特別な値になります。`vim.NIL` は `nil` ではないので、`if preset.displayName then` と書くと、`null` でも「値がある」と判断されてしまいます。

```vim
:lua =vim.json.decode('{ "a": null, "b": 1 }')
:lua =vim.json.decode('{ "a": null, "b": 1 }', { luanil = { object = true, array = true } })
```

1 つ目は `{ a = vim.NIL, b = 1 }`、2 つ目は `{ b = 1 }` です。2 つ目の引数の `luanil` で、オブジェクトの中と配列の中の `null` を `nil` にするよう指定しています。プリセットのファイルでは `null` を「指定しない」の意味で使うことがあるので、`nil` として読みます。

JSON として正しくない文字列を渡すと、`vim.json.decode()` はエラーを投げます。利用者が `CMakePresets.json` を書きかけのときにも `:CxxPreset` が使われるかもしれないので、`pcall()`（第13章）で受け止めて、メッセージにします。

### 受け継ぎのきまり

第23章の `CMakePresets.json` では、`debug` などの configure のプリセットが、`inherits` で `base` を受け継いでいました。cxxkit.nvim が知りたいのは、ビルドのプリセットの次の 3 つです。

- **`name`**：`cmake --build --preset` に渡す名前。
- **`configurePreset`**：先に configure をするときに `cmake --preset` に渡す名前。
- **一覧に表示する名前**：`displayName` があればそれ。

`configurePreset` は、ビルドのプリセットどうしでも受け継げます。たとえば、次の `release` は `configurePreset` を書いていませんが、`base` から受け継いで `release` になります。

```json
"buildPresets": [
  { "name": "base", "hidden": true, "configurePreset": "release", "jobs": 8 },
  { "name": "release", "inherits": "base" }
]
```

そこで、プリセットに値が無ければ `inherits` の先を探す関数を作ります。CMake のドキュメント（cmake-presets(7)）によると、受け継ぎには次のきまりがあります。

- `inherits` は、文字列 1 つか、文字列のリスト。
- 複数のプリセットを受け継いで、同じ項目に違う値があるときは、リストの前にあるプリセットの値を使う。
- `name`、`hidden`、`inherits`、`description`、`displayName` の 5 つは受け継がない。

`hidden` が受け継がれないのは大事な点です。`base` が `hidden: true` でも、それを受け継いだ `release` は隠れません。C++ で言えば、基底クラスが抽象クラスでも、派生クラスは抽象とは限らない、というのと似ています。

`displayName` も受け継がれないので、textkit のビルドのプリセットには表示する名前がありません。そこで、ビルドのプリセットに `displayName` が無ければ、そのビルドのプリセットが使う configure のプリセットの `displayName` を使うことにします。textkit なら、`debug` は「MSVC Debug」と表示されます。

### CMakeUserPresets.json

CMake は、`CMakePresets.json` のほかに `CMakeUserPresets.json` も読みます。`CMakePresets.json` はプロジェクトで共有するもの、`CMakeUserPresets.json` は自分だけの設定を書くもので、Git には入れません。`CMakeUserPresets.json` のプリセットは、`CMakePresets.json` のプリセットを受け継げます。そこで、2 つのファイルを読んで、プリセットを 1 つの表にまとめてから、受け継ぎをたどります。

### lua\cxxkit\presets.lua

`lua\cxxkit\presets.lua` を、次の内容で作ります。

```lua
-- CMake のプリセットのファイル（CMakePresets.json と CMakeUserPresets.json）を読む
local M = {}

-- 読むファイル。CMakeUserPresets.json は CMakePresets.json のプリセットを受け継げるので、あとに読む
M.files = { "CMakePresets.json", "CMakeUserPresets.json" }

-- JSON の文字列を Lua のテーブルにする。読めなければ nil とエラーのメッセージを返す
-- 画面やファイルには触れない（第38章でテストする）
function M.decode(text)
  -- Windows のエディターが先頭に付けることがある BOM（EF BB BF の 3 バイト）を除く
  text = text:gsub("^\239\187\191", "")
  local ok, data = pcall(vim.json.decode, text, { luanil = { object = true, array = true } })
  if not ok then
    return nil, data
  end
  if type(data) ~= "table" then
    return nil, "JSON のオブジェクトではありません"
  end
  return data
end

-- inherits を、名前のリストにそろえる（文字列 1 つで書いてもよいので）
local function parents(preset)
  local inherits = preset.inherits
  if type(inherits) == "string" then
    return { inherits }
  end
  return inherits or {}
end

-- preset の key の値を返す。preset に無ければ、inherits の先を前から順に探す
-- by_name は、名前からプリセットを引くテーブル
function M.field(by_name, preset, key, depth)
  depth = depth or 0
  if preset[key] ~= nil then
    return preset[key]
  end
  if depth > 10 then
    return nil -- 受け継ぎが輪になっているときに、止まらなくなるのを防ぐ
  end
  for _, name in ipairs(parents(preset)) do
    local parent = by_name[name]
    if parent then
      local value = M.field(by_name, parent, key, depth + 1)
      if value ~= nil then
        return value
      end
    end
  end
  return nil
end

-- decode() したファイルの中身のリストから、選べるビルドのプリセットの一覧を作る
-- 要素は { name = ビルドのプリセットの名前, configure = configure のプリセットの名前, label = 表示する名前 }
function M.build_presets(files)
  local configure_by_name, build_by_name, order = {}, {}, {}
  for _, data in ipairs(files) do
    for _, preset in ipairs(data.configurePresets or {}) do
      configure_by_name[preset.name] = preset
    end
    for _, preset in ipairs(data.buildPresets or {}) do
      build_by_name[preset.name] = preset
      table.insert(order, preset.name)
    end
  end

  local result = {}
  for _, name in ipairs(order) do
    local preset = build_by_name[name]
    -- hidden は受け継がれないので、そのプリセット自身の値だけを見る
    if not preset.hidden then
      local configure_name = M.field(build_by_name, preset, "configurePreset")
      local configure = configure_by_name[configure_name]
      if configure then
        table.insert(result, {
          name = name,
          configure = configure_name,
          -- displayName も受け継がれない。無ければ configure のプリセットの displayName、それも無ければ名前
          label = preset.displayName or configure.displayName or name,
        })
      end
    end
  end
  return result
end

-- root のフォルダーのプリセットのファイルを読み、ビルドのプリセットの一覧を返す
-- ファイルが無いか、読めないときは nil とエラーのメッセージを返す
function M.load(root)
  local files = {}
  for _, filename in ipairs(M.files) do
    local path = vim.fs.joinpath(root, filename)
    if vim.uv.fs_stat(path) then
      local text = table.concat(vim.fn.readfile(path), "\n")
      local data, err = M.decode(text)
      if not data then
        return nil, ("%s を読めません: %s"):format(filename, err)
      end
      table.insert(files, data)
    end
  end
  if #files == 0 then
    return nil, root .. " に CMakePresets.json がありません"
  end
  return M.build_presets(files)
end

return M
```

- **`M.decode(text)`**：JSON の文字列を読んで、テーブルを返します。読めなければ `nil` とエラーのメッセージを返します。`pcall()` は、成功すれば `true` と関数の戻り値を、失敗すれば `false` とエラーのメッセージを返すのでした。
- **BOM を除く**：Windows のエディターの中には、UTF-8 のファイルの先頭に BOM（バイト順マーク。`EF BB BF` の 3 バイト）を付けるものがあります。BOM の付いた文字列は JSON として読めないので、先に取り除きます。Lua の文字列の中の `\239` は、10 進数で書いた 1 バイトです（`0xEF` が 239）。
- **`M.field(by_name, preset, key)`**：`preset` に `key` の値があればそれを、無ければ `inherits` の先を前から順に、さらにその先へとたどって探します。受け継ぎが輪になった間違ったファイルでも止まるように、深さを 10 までにしています。
- **`M.build_presets(files)`**：2 つのファイルのプリセットを、名前から引ける表（`by_name`）にまとめます。ビルドのプリセットは、ファイルに書かれた順を `order` に覚えておき、その順に一覧を作ります。`hidden` のものと、configure のプリセットが見つからないものは除きます。
- **`M.load(root)`**：プロジェクトのフォルダーから 2 つのファイルを読み、`build_presets()` に渡します。`vim.fn.readfile()` は、ファイルを行のリストとして返す Vim script の関数です。

`decode()`、`field()`、`build_presets()` の 3 つは、ファイルも画面も使いません。文字列やテーブルを受け取って、テーブルを返すだけです。第32章の設計メモの決まりのとおりで、第38章では、この 3 つにいろいろな JSON を渡してテストします。

### 試す

textkit の `src\word_counter.cpp` を開き、コマンドラインから `load()` を呼んでみます（`:restart` は要りません。新しいモジュールは、初めて `require()` したときに読み込まれます）。

```vim
:lua =require("cxxkit.presets").load(require("cxxkit.project").root(0))
```

```
{ {
    configure = "debug",
    label = "MSVC Debug",
    name = "debug"
  }, {
    configure = "release",
    label = "MSVC Release",
    name = "release"
  }, {
    configure = "clang-debug",
    label = "clang-cl Debug",
    name = "clang-debug"
  } }
```

`CMakePresets.json` の最後の `}` をわざと消して保存し、もう一度実行すると、`nil` と `CMakePresets.json を読めません: ...` というメッセージが返ります。確かめたら元に戻してください。

### 読まないもの

プリセットのファイルには、ほかにも機能がありますが、`presets.lua` では次のものを扱いません。

- **`include`**：ほかの JSON ファイルを取り込む機能（版 4 から）。
- **`condition`**：「Windows のときだけ使える」のような、プリセットを使える条件（版 3 から）。条件に合わないプリセットも一覧に出るので、選ぶと `cmake` がエラーを出します。
- **`${...}` のマクロ**：`displayName` の中のマクロは、展開せずにそのまま表示します。

どれも textkit では使っていません。使うプロジェクトでも、`cmake` に渡すのはプリセットの名前だけなので、ビルドそのものは CMake が正しく行います。困るのは一覧の表示だけです。`include` を読む方法は、練習問題で考えます。

## 33.3 vim.async で順に書く

### 入れ子が深くなる

`:CxxBuild` を、プリセットをまだ選んでいないときに実行すると、次の順に処理が進みます。

1. 一覧を出して、利用者が選ぶのを待つ。
2. `cmake --preset debug` で configure をして、終わるのを待つ。
3. `cmake --build --preset debug` でビルドをして、終わるのを待つ。
4. 結果を知らせる。

第30章の書き方、つまり「終わったら呼ばれる関数」を渡す書き方では、待つたびに入れ子が 1 段深くなります。

```lua
vim.ui.select(list, opts, function(preset)
  if not preset then
    return
  end
  vim.system({ "cmake", "--preset", preset.configure }, { cwd = root }, function(r1)
    vim.schedule(function()
      if r1.code ~= 0 then
        return
      end
      vim.system({ "cmake", "--build", "--preset", preset.name }, { cwd = root }, function(r2)
        vim.schedule(function()
          -- やっと結果を知らせられる
        end)
      end)
    end)
  end)
end)
```

これに「プリセットを選んであれば 1 と 2 を飛ばす」という分かれ道を加えると、同じ処理を 2 か所に書くか、関数に分けて渡し合うことになり、読みにくくなっていきます。

`vim.async` を使うと、同じ処理を上から順に書けます。

```lua
local async = vim.async

async.run(function()
  local preset = async.await(3, vim.ui.select, list, opts)
  if not preset then
    return
  end
  local r1 = async.await(3, vim.system, { "cmake", "--preset", preset.configure }, { cwd = root })
  async.await(vim.schedule)
  if r1.code ~= 0 then
    return
  end
  local r2 = async.await(3, vim.system, { "cmake", "--build", "--preset", preset.name }, { cwd = root })
  async.await(vim.schedule)
  -- 結果を知らせる
end)
```

第30章で見たとおり、`async.await(3, f, ...)` は、`f` の 3 番目の引数に「タスクを再開する関数」を渡して `f` を呼び、呼ばれるまでタスクを一時停止します。`vim.ui.select()` も 3 番目の引数が選ばれたときの関数なので、同じ形で待てます。再開する関数が受け取った引数が、そのまま `await()` の戻り値になります（`vim.ui.select()` なら、選んだ項目と番号の 2 つです）。

この書き方で気をつけることが 3 つあります。

**1. vim.system() を待ったあとは、vim.schedule() も待つ**

`vim.system()` の終わったときの関数は、API を呼べない場面で呼ばれるのでした（第30章）。`await()` で待った場合も、タスクはその場面で再開します。そこで、直後に `async.await(vim.schedule)` を入れて、API を呼べる場面に移ってから先へ進みます。`vim.schedule(f)` は 1 番目の引数が関数なので、位置の数字を省いた `await(vim.schedule)` の形で待てます。

`vim.ui.select()` のあとにも同じ 1 行を入れています。Neovim に付属の `vim.ui.select()` は、選ばれるとすぐに（API を呼べる場面のまま）関数を呼びますが、telescope.nvim などで差し替えた版が、どの場面で呼ぶかはわからないからです。

**2. タスクのエラーは、自分で受け取る**

`async.run()` で始めたタスクの中でエラーが起きても、何もしなければ画面には出ません。エラーはタスクの結果として残り、誰かが受け取るのを待ちます（`:help Task:raise_on_error()`）。そこで、タスクの `:on_complete()` で、終わったときに呼ばれる関数を登録しておきます。この関数は、エラーなく終われば `nil` を、エラーで終われば 1 番目の引数にエラーを受け取ります。

**3. 止めると "closed" で終わる**

タスクの `:close()` を呼ぶと、タスクは次に一時停止したところで止まります。`vim.system()` を待っている途中なら、その `cmake` のプロセスも止まります。`vim.system()` が返す `SystemObj` は、0.13 から `vim.async` の「閉じられるもの」（`:help vim.async.Closable`）になっていて、待っているタスクを閉じると、プロセスに止まるよう知らせるからです（`:help SystemObj:close()`）。止められたタスクは、`"closed"` というエラーで終わります。

### 出力をそのつど受け取る

第30章の `:CxxFormat` では、clang-format の出力を、終わってから `result.stdout` でまとめて受け取りました。ビルドの出力は、ビルドの途中から少しずつ出てきます。出てくるそばから quickfix リストに入れたいので、`vim.system()` の `stdout` と `stderr` に関数を渡します。

```lua
vim.system(cmd, {
  stdout = function(err, data)
    -- data は出力のかたまり。出力が終わると nil
  end,
})
```

渡した関数は、出力が届くたびに呼ばれます。気をつけることが 3 つあります。

- **かたまりは、行の区切りと関係ない**：1 回に届くのは、OS のパイプから読めた分だけです。1 行の途中で切れていることも、何行かまとまっていることもあります。そこで、最後の改行のうしろの「残り」をとっておき、次のかたまりの頭に付けてから行に分けます。出力が終わったとき（`data` が `nil`）に残りがあれば、それも 1 行として渡します。
- **`\r` は自分で除く**：`text = true` の「`\r\n` を `\n` にそろえる」働きは、出力をまとめて受け取るときだけのもので、関数を渡したときには効きません（0.13 の `runtime/lua/vim/_core/system.lua`）。Windows のプログラムの出力は行の終わりが `\r\n` なので、行に分けたあとで `\r` を除きます。
- **API を呼べない場面で呼ばれる**：終わったときの関数と同じです。quickfix リストに入れる処理は、`vim.schedule()` に包みます。

### quickfix リストに足していく

quickfix リストは、`vim.fn.setqflist()` で作ったり、項目を足したりできます（`:help setqflist()`）。

```lua
-- 新しいリストを、リストの積み重ね（quickfix stack）のいちばん上に作る
vim.fn.setqflist({}, " ", { nr = "$", title = "cxxkit: build debug" })
-- 作ったリストの id を取り出す
local qf_id = vim.fn.getqflist({ nr = "$", id = 0 }).id

-- 行を errorformat で読み取って、そのリストに足す
vim.fn.setqflist({}, "a", { id = qf_id, lines = { "C:\\src\\a.cpp(41): error C2065: ..." }, efm = efm })
```

- **2 番目の引数**：`" "` は新しいリストを作る、`"a"` は今あるリストに足す、という意味です。`nr = "$"` で、積み重ねのいちばん上に作ります。`:make` を実行するたびに新しいリストができ、`:colder` と `:cnewer` で前のリストに戻れたのと同じ仕組みです（第10章）。
- **`id`**：リストには、作られたときに番号とは別の id が付きます。リストの番号（`nr`）は、新しいリストが作られるとずれることがありますが、id は変わりません。ビルドの途中で利用者が `:grep` をしても、ビルドの出力が `:grep` のリストに混ざらないよう、id でリストを指定します（`:help quickfix-ID`）。
- **`lines` と `efm`**：`lines` に渡した行を、`efm` の errorformat で読み取って項目にします。`:make` が出力を読むのと同じ処理です。読み取れなかった行も、文字だけの項目として入ります。

1 行ずつ別々に `setqflist()` に渡すので、何行にもまたがるエラーを読む書式（`%A` や `%C`、第23章）は働きません。MSVC と clang-cl のエラーは 1 行で場所がわかるので、困りません。

### 文字コードをそろえる

第23章では、MSVC の日本語のメッセージを読むために、`makeencoding=char` を設定しました。`:make` は、出力をこの文字コードから UTF-8 に変換してから読みます。`vim.system()` で受け取った出力は変換されないので、自分で `vim.iconv()` を呼びます。

```lua
line = vim.iconv(line, "char", "utf-8") or line
```

`vim.iconv(文字列, 変換元, 変換先)` は、変換した文字列を返し、変換できなければ `nil` を返します（`:help vim.iconv()`）。文字コードの名前の扱いは `makeencoding` と同じ仕組みなので（0.13 の `src/nvim/lua/stdlib.c` と `src/nvim/mbyte.c`）、`"char"` を渡すと Windows の既定の文字コードとして変換されます。変換できなかったときは、`or line` で元の行のまま使います。

### lua\cxxkit\build.lua

ここまでを合わせて、`lua\cxxkit\build.lua` を作ります。少し長いので、上から順に読んでいきます。

```lua
-- CMake のプリセットを選び、configure とビルドを裏で行い、出力を quickfix リストに入れる
local M = {}

local async = vim.async

-- プロジェクトのフォルダーごとに、動いているタスク。キーはフォルダーのパス
local running = {}

-- 出力のかたまりを行に分けて、行のリストを on_lines に渡す関数を作る
-- かたまりは行の途中で切れていることがあるので、残りは次のかたまりの頭に付ける
local function line_reader(on_lines)
  local rest = ""
  return function(err, data)
    if err then
      return
    end
    if data == nil then -- 出力の終わり
      if rest ~= "" then
        on_lines({ rest })
      end
      rest = ""
      return
    end
    local lines = vim.split(rest .. data, "\n", { plain = true })
    rest = table.remove(lines) -- 最後の要素は、改行で終わっていない残り
    for i, line in ipairs(lines) do
      lines[i] = line:gsub("\r$", "") -- Windows の改行の \r を除く
    end
    if #lines > 0 then
      on_lines(lines)
    end
  end
end

-- 新しい quickfix リストを作り、その id を返す
local function new_qflist(title)
  vim.fn.setqflist({}, " ", { nr = "$", title = title })
  return vim.fn.getqflist({ nr = "$", id = 0 }).id
end

-- cmd を root で動かし、出力を quickfix リスト qf_id に足していく
-- タスクの中から呼ぶ。終わるまで待って、終了コードを返す
local function run(cmd, root, qf_id)
  local options = require("cxxkit.config").options.build
  local efm = table.concat(options.errorformat, ",")

  -- 出力の行を quickfix リストに足す。API を呼べない場面で呼ばれるので、あとで実行する
  local function add_lines(lines)
    vim.schedule(function()
      if options.encoding ~= "" then
        for i, line in ipairs(lines) do
          -- 変換できなければ、そのままの行を使う
          lines[i] = vim.iconv(line, options.encoding, "utf-8") or line
        end
      end
      vim.fn.setqflist({}, "a", { id = qf_id, lines = lines, efm = efm })
    end)
  end

  -- 何を実行したかを、リストの 1 行目に書いておく（ここはまだ API を呼べる場面）
  vim.fn.setqflist({}, "a", { id = qf_id, lines = { "> " .. table.concat(cmd, " ") }, efm = efm })

  local result = async.await(3, vim.system, cmd, {
    cwd = root,
    env = options.env,
    stdout = line_reader(add_lines),
    stderr = line_reader(add_lines),
  })
  -- ここから下で API を呼べるようにする。足した行も、この前に quickfix リストに入る
  async.await(vim.schedule)
  return result.code
end

-- quickfix リスト qf_id の中の、エラーと警告の数を数える
local function count_errors(qf_id)
  local count = 0
  for _, item in ipairs(vim.fn.getqflist({ id = qf_id, items = 0 }).items) do
    if item.valid == 1 then
      count = count + 1
    end
  end
  return count
end

-- 一覧からプリセットを選ばせて、選んだプリセットを返す。選ばなければ nil
-- タスクの中から呼ぶ
local function select_preset(root)
  local list, err = require("cxxkit.presets").load(root)
  if not list then
    require("cxxkit.log").error(err)
    return nil
  end
  if #list == 0 then
    require("cxxkit.log").warn("ビルドのプリセットがありません")
    return nil
  end

  local state = require("cxxkit.project").state(root)
  local choice = async.await(3, vim.ui.select, list, {
    prompt = "ビルドのプリセット",
    format_item = function(item)
      local mark = (state.preset and state.preset.name == item.name) and "* " or "  "
      return ("%s%s (%s)"):format(mark, item.label, item.name)
    end,
  })
  -- vim.ui.select() を差し替えるプラグインは、選んだあと API を呼べない場面で戻ることがある
  async.await(vim.schedule)
  return choice
end

-- configure をする。成功すれば true
local function configure(root, preset, qf_id)
  local code = run({ "cmake", "--preset", preset.configure }, root, qf_id)
  if code ~= 0 then
    require("cxxkit.log").error(("configure に失敗しました（%s）"):format(preset.configure))
    vim.cmd.copen()
    return false
  end
  return true
end

-- ビルドをして、結果を知らせる
local function build(root, preset, qf_id)
  local code = run({ "cmake", "--build", "--preset", preset.name }, root, qf_id)
  local errors = count_errors(qf_id)
  if code == 0 then
    require("cxxkit.log").info(("ビルドが終わりました（%s）"):format(preset.name))
  else
    require("cxxkit.log").error(("ビルドに失敗しました（%s）"):format(preset.name))
  end
  if code ~= 0 and errors == 0 then
    vim.cmd.copen() -- 場所を読み取れるエラーが無くても、出力を見られるようにする
  else
    vim.cmd.cwindow() -- エラーや警告があれば開き、無ければ閉じる
  end
end

-- root でタスクを始める。前のタスクが動いていれば、始めない
local function start(root, fn)
  if vim.fn.executable("cmake") == 0 then
    require("cxxkit.log").error("cmake が見つかりません。Developer PowerShell から Neovim を起動してください（第23章）")
    return
  end
  if running[root] then
    require("cxxkit.log").warn("ビルドの途中です。止めるときは :CxxBuildStop を実行してください")
    return
  end
  local task = async.run(fn)
  running[root] = task
  task:on_complete(function(err)
    vim.schedule(function()
      if running[root] == task then
        running[root] = nil
      end
      if err == "closed" then
        require("cxxkit.log").warn("ビルドを止めました")
      elseif err ~= nil then
        require("cxxkit.log").error(task:traceback(err))
      end
    end)
  end)
end

-- 今のバッファのプロジェクトのフォルダーを返す。見つからなければ知らせて nil
local function current_root()
  local root = require("cxxkit.project").root(0)
  if not root then
    require("cxxkit.log").warn("CMakePresets.json のあるフォルダーが見つかりません")
    return nil
  end
  return vim.fs.normalize(root)
end

-- :CxxPreset。プリセットを選んで、configure をする
function M.select()
  local root = current_root()
  if not root then
    return
  end
  start(root, function()
    local preset = select_preset(root)
    if not preset then
      return
    end
    local qf_id = new_qflist("cxxkit: configure " .. preset.configure)
    if configure(root, preset, qf_id) then
      -- configure が成功してから覚える
      require("cxxkit.project").state(root).preset = preset
      require("cxxkit.log").info(("プリセットを %s にしました"):format(preset.name))
    end
  end)
end

-- :CxxBuild。選んであるプリセットでビルドする。まだ選んでいなければ、選んで configure してから
function M.build()
  local root = current_root()
  if not root then
    return
  end
  vim.cmd.wall() -- 変更したファイルを保存してからビルドする
  start(root, function()
    local state = require("cxxkit.project").state(root)
    local preset = state.preset or select_preset(root)
    if not preset then
      return
    end
    local qf_id = new_qflist("cxxkit: build " .. preset.name)
    if not state.preset then
      if not configure(root, preset, qf_id) then
        return
      end
      state.preset = preset
    end
    build(root, preset, qf_id)
  end)
end

-- :CxxBuildStop。動いているビルドを止める
function M.stop()
  local root = current_root()
  if not root then
    return
  end
  if not running[root] then
    require("cxxkit.log").info("動いているビルドはありません")
    return
  end
  running[root]:close()
end

return M
```

関数ごとに見ていきます。

- **`line_reader(on_lines)`**：「出力をそのつど受け取る」で見た、かたまりを行に分ける関数を作ります。`vim.split()` で改行ごとに分けると、最後の要素は改行で終わっていない残り（ちょうど改行で終わっていれば空の文字列）になるので、`table.remove()` で取り出して `rest` に残します。`stdout` と `stderr` に、別々に作って渡します。2 つの出力は別々のパイプから届くので、残りも別々に持つ必要があるからです。
- **`new_qflist(title)`**：新しい quickfix リストを作り、その id を返します。
- **`run(cmd, root, qf_id)`**：`cmd` をプロジェクトのフォルダーで動かし、出力を quickfix リストに足していきます。最初に、実行するコマンドを `> cmake --build --preset debug` のような 1 行にしてリストに入れておきます。`cwd = root` を指定するのは、`cmake --preset` と `cmake --build --preset` が、今のフォルダーの `CMakePresets.json` を読むからです。`env` には、設定の環境変数を渡します。`vim.system()` の `env` は、Neovim の環境変数に加える形で働くので、Developer PowerShell の環境はそのまま受け継がれます。タスクの中から呼び、終わるまで待って終了コードを返します。
- **`count_errors(qf_id)`**：リストの項目のうち、errorformat で場所を読み取れたもの（`valid` が 1）を数えます。
- **`select_preset(root)`**：プリセットの一覧を読み、`vim.ui.select()` で選ばせます。`format_item` で、表示する名前とプリセットの名前を並べ、今選んでいるプリセットには `*` を付けます。
- **`configure()` と `build()`**：`run()` で `cmake` を動かし、結果を知らせます。ビルドが失敗したのに場所を読み取れるエラーが無ければ `:copen` で quickfix のウィンドウを開きます。CMake のエラーなど、場所を読み取れない失敗でも、出力を読めるようにするためです。それ以外は `:cwindow` を使います。`:cwindow` は、場所のわかるエラーや警告があればウィンドウを開き、無ければ（開いていれば）閉じます。
- **`start(root, fn)`**：`fn` をタスクとして始めます。`cmake` が見つからないときと、同じプロジェクトでタスクが動いているときは始めません。タスクは `running` にプロジェクトのフォルダーごとに覚え、`:on_complete()` で、終わったら `running` から消し、止められたかエラーで終わったときはメッセージを出します。`on_complete()` の関数も API を呼べない場面で呼ばれることがあるので、`vim.schedule()` で包んでいます。エラーには `task:traceback(err)` で、どこで起きたかの情報を付けます。
- **`M.select()`、`M.build()`、`M.stop()`**：3 つのコマンドから呼ぶ関数です。`M.build()` は、`:wall` で変更したファイルを保存してからタスクを始めます。プリセットを選んでいなければ、選んで configure をしてからビルドします。選んだプリセットは、configure が成功してから `project.state(root).preset` に覚えます。

`M.build()` のタスクの中身を読むと、「選んでいなければ選ぶ」「選んだばかりなら configure をする」という分かれ道が、普通の `if` で書けているのがわかります。これが `vim.async` を使ういちばんの利点です。

### 2 つのビルドを同時に動かさない

`start()` は、同じプロジェクトでタスクが動いていれば、新しいタスクを始めません。同じ `build\debug` フォルダーで 2 つの Ninja が同時に動くと、互いのファイルを書き換え合って、おかしな結果になることがあるからです。

前のビルドを止めて新しいビルドを始める、という作りもありえます。ただ、Windows でプロセスを止めると、止まるのは `vim.system()` が始めた `cmake` のプロセスで、その下で動いている Ninja やコンパイラーがすぐに止まるとは限りません。止まりきらないうちに次のビルドを始めると、同じことが起きます。そこで、止めるのは利用者が `:CxxBuildStop` で決めることにし、自動では止めません。

## 33.4 設定と、ヘルスチェックと、ヘルプ

### 設定に build を加える

`lua\cxxkit\config.lua` の既定の設定に、`build` のテーブルを加えます。第32章の設計メモで決めたとおり、機能ごとの設定は、機能の名前のテーブルにまとめます。

```lua
  -- :CxxPreset と :CxxBuild の設定（第33章で使う）
  build = {
    -- 出力からエラーの場所を読み取る errorformat。1 つの要素が 1 つの書式
    errorformat = {
      [[%f(%l\,%c): %trror: %m]], -- clang-cl: C:\...\a.cpp(41,12): error: ...
      [[%f(%l\,%c): %tarning: %m]], -- clang-cl: C:\...\a.cpp(41,12): warning: ...
      [[%f(%l): %t%*\D%n: %m]], -- MSVC: C:\...\a.cpp(41): error C2065: ...
      [[%f(%l\,%c): %t%*\D%n: %m]], -- MSVC: C:\...\a.cpp(41,12): error C2065: ...
    },
    -- 出力の文字コード。"char" は Windows の既定の文字コード、"" なら変換しない
    encoding = "char",
    -- cmake に加える環境変数。たとえば { VSLANG = "1033" } で MSVC のメッセージが英語になる
    env = {},
  },
```

- **`errorformat`**：第23章の `compiler\cmake.lua` と同じ書式です。第23章では `CompilerSet` で書いたので、`,` の前に `\\`、空白の前に `\` が要りましたが、ここでは Lua の文字列でそのまま値を書くので、`,` の前の `\` が 1 つだけになります。リストにして、`run()` で `,` でつないでいます。
- **`encoding`**：既定は第23章と同じ `"char"` です。
- **`env`**：既定は空です。英語のメッセージのほうがよい人は、`{ VSLANG = "1033" }` を設定します（第23章の 23.4 節）。この設定は cxxkit.nvim のビルドだけに効くので、`vim.env.VSLANG` を変えるのと違って、ほかのコマンドには影響しません。

同じ書式を第23章のコンパイラープラグインにも書いたので、二重に書いているように見えます。ただ、コンパイラープラグインは読者の設定の一部で、cxxkit.nvim を使うほかの人の手元にはありません。プラグインは、自分が動くのに要るものを自分で持っている必要があります。それに、コンパイラープラグインの設定は C++ のバッファにしか無いので、`CMakeLists.txt` のバッファから `:CxxBuild` を実行したときには使えません。

`M.validate()` には、次の 4 行を加えます。

```lua
  vim.validate("opts.build", options.build, "table")
  validate_string_list("opts.build.errorformat", options.build.errorformat)
  vim.validate("opts.build.encoding", options.build.encoding, "string")
  vim.validate("opts.build.env", options.build.env, "table")
```

`setup()` は、利用者の設定を `vim.tbl_deep_extend()` で既定の設定に重ねるのでした（第31章）。辞書のテーブルは中まで重ねるので、`setup({ build = { env = { VSLANG = "1033" } } })` と書けば、`errorformat` と `encoding` は既定のまま残ります。リストのテーブルは丸ごと置き換わるので、`errorformat` を指定すると、既定の 4 つの書式は使われなくなります。

### ヘルスチェック

`lua\cxxkit\health.lua` の `check_tools()` に、`cmake` を確かめる部分を加えます。

```lua
  if vim.fn.executable("cmake") == 1 then
    local result = vim.system({ "cmake", "--version" }, { text = true }):wait()
    -- 1 行目（cmake version で始まる行）だけを表示する
    health.ok("cmake: " .. vim.split(result.stdout or "", "\n")[1])
  else
    health.warn(
      "cmake が見つかりません。:CxxPreset と :CxxBuild は使えません",
      "Developer PowerShell から Neovim を起動してください（第23章）"
    )
  end
```

`check_config()` の「知らない名前」の確かめも、`build` の中の名前まで見るようにします。`build = { envs = { ... } }` と打ち間違えると、`envs` は使われずに無視されるからです。

```lua
  -- 知らない名前。打ち間違いは、エラーにせず警告にする
  local function warn_unknown(name)
    health.warn(
      ("知らない設定の名前があります: %s"):format(name),
      "打ち間違いがないか確かめてください。使える名前は :help cxxkit-config にあります"
    )
  end
  for name, value in pairs(config.user_opts) do
    local default = config.defaults[name]
    if default == nil then
      warn_unknown(name)
    elseif type(default) == "table" and not vim.islist(default) and type(value) == "table" then
      -- build = { ... } のような、機能ごとのテーブルの中の名前も確かめる
      for sub in pairs(value) do
        if default[sub] == nil then
          warn_unknown(name .. "." .. sub)
        end
      end
    end
  end
```

`vim.islist()` は、テーブルがリスト（1 から続く整数だけがキー）なら `true` を返します。`header_extensions` のようなリストの設定は、中の名前を確かめる対象から外しています。

### :CxxkitInfo とヘルプ

`lua\cxxkit\init.lua` の `M.info()` で、プロジェクトの行のあとに、選んでいるプリセットを表示します。

```lua
    local root = require("cxxkit.project").root(path)
    table.insert(lines, "プロジェクト：" .. (root or "（見つかりません）"))
    if root then
      local preset = require("cxxkit.project").state(root).preset
      table.insert(lines, "ビルドのプリセット：" .. (preset and preset.name or "（まだ選んでいません）"))
    end
```

`doc\cxxkit.txt` には、`build` の設定、3 つのコマンド、`<Plug>(CxxBuild)` を加えます。たとえば `:CxxBuild` は次のように書きます。全体は付録F にあります。

```
:CxxBuild						*:CxxBuild*
    変更したファイルを保存し、選んであるプリセットでビルドします。まだ
    選んでいなければ、先に |:CxxPreset| と同じことをします。ビルドは裏で
    行い、出力を新しい |quickfix| リストに入れます。エラーがあれば、
    quickfix のウィンドウを開きます。
```

「3. コマンド」の節の最初の、「どこでも使えるコマンド」の説明にも、3 つのコマンドを加えておきます。

## 33.5 コマンドとキーマップ

`plugin\cxxkit.lua` の最後に、3 つのコマンドと `<Plug>` のキーマップを加えます。

```lua
-- ビルドはヘッダーやソース以外（CMakeLists.txt など）からもしたいので、どのバッファでも使えるコマンドにする
vim.api.nvim_create_user_command("CxxPreset", function()
  require("cxxkit.build").select()
end, { desc = "CMake のビルドのプリセットを選んで、configure をする" })

vim.api.nvim_create_user_command("CxxBuild", function()
  require("cxxkit.build").build()
end, { desc = "選んであるプリセットで、裏でビルドする" })

vim.api.nvim_create_user_command("CxxBuildStop", function()
  require("cxxkit.build").stop()
end, { desc = "動いているビルドを止める" })

vim.keymap.set("n", "<Plug>(CxxBuild)", function()
  require("cxxkit.build").build()
end, { desc = "選んであるプリセットで、裏でビルドする" })
```

`:CxxPreset` などは `nvim_create_user_command()` で作るので、どのバッファでも使えます。`:CxxSwitch` などの 1 つのファイルにかかわるコマンドは `ftplugin\c.lua` で C と C++ のバッファにだけ作り、プロジェクト全体にかかわるコマンドは `plugin\cxxkit.lua` でどこでも使えるように作る、という分け方です。この分け方も、設計メモの「決まり」に書き加えておきます。

```markdown
- プロジェクト全体にかかわるコマンド（`:CxxPreset` など）は `plugin/` で作り、どのバッファでも使えるようにする。
  1 つのファイルにかかわるコマンド（`:CxxSwitch` など）は `ftplugin/` で、C と C++ のバッファにだけ作る。
- いくつかの非同期の処理を順に行うときは `vim.async` を使う（第33章から）。
```

`plugin\cxxkit.lua` は起動のたびに実行されるので、小さく保つのでした（第26章）。コマンドの中で `require("cxxkit.build")` を呼ぶので、`build.lua` が読み込まれるのは、初めてコマンドを使ったときです。

### 自分の設定のキーマップ

自分の設定（`nvim-config`）の `lua\my\keymaps.lua` で、第23章で作った `<leader>m` を、`:make` から `<Plug>(CxxBuild)` に替えます。プリセットを選び直す `<leader>M` も加えます。

```lua
-- 変更したバッファをすべて保存し、裏でビルドする（cxxkit.nvim、第33章。第23章の :make から替えた）
vim.keymap.set("n", "<leader>m", "<Plug>(CxxBuild)", { desc = "保存して裏でビルドする" })

-- ビルドのプリセットを選び直す（cxxkit.nvim、第33章）
vim.keymap.set("n", "<leader>M", "<Cmd>CxxPreset<CR>", { desc = "ビルドのプリセットを選ぶ" })
```

保存は `:CxxBuild` の中で行うので、キーマップに `:wall` は要りません。`:make` と `compiler\cmake.lua` はそのまま残しておけば、Neovim を止めてでもすぐ結果を見たいときに使えます。

## 33.6 試す

Developer PowerShell から Neovim を起動して（`:restart` でもかまいません）、textkit の `src\word_counter.cpp` を開きます。

### 動く環境を確かめる

`:checkhealth cxxkit` を実行すると、`clang-format` の行の下に、`cmake` の行が加わっています。

```
- ✅ OK cmake: cmake version ...
```

### 最初のビルド

1. `<leader>m`（`:CxxBuild`）を押します。プリセットをまだ選んでいないので、画面の下に一覧が出ます。

   ```
   ビルドのプリセット
   1:   MSVC Debug (debug)
   2:   MSVC Release (release)
   3:   clang-cl Debug (clang-debug)
   ```

2. `1` を入力して `<Enter>` を押します。configure とビルドが裏で始まります。この間も、`j` や `k` でカーソルを動かせます。
3. 少しすると `cxxkit: ビルドが終わりました（debug）` と出ます。
4. `:copen` で quickfix のウィンドウを開くと、出力が入っています。

   ```
   || > cmake --preset debug
   || Preset CMake variables:
   ...
   || > cmake --build --preset debug
   || ninja: no work to do.
   ```

   （第23章でビルドしてあれば、ビルドするものが無いので `no work to do` になります。形はおおよそです。）

5. `:chistory` を実行すると、quickfix リストの積み重ねが、タイトルと一緒に表示されます。いちばん上が `cxxkit: build debug` です。
6. `:CxxkitInfo` で、「ビルドのプリセット：debug」と表示されることを確かめます。

### エラーを読み取る

第23章と同じく、41 行目の `return word_total_;` を `return word_totl_;` に書き換えます。保存せずに `<leader>m` を押してください。

`:CxxBuild` が保存してからビルドするので、`cxxkit: ビルドに失敗しました（debug）` と出て、quickfix のウィンドウが開きます。

```
|| > cmake --build --preset debug
|| [1/3] Building CXX object CMakeFiles/textkit.dir/src/word_counter.cpp.obj
|| FAILED: CMakeFiles/textkit.dir/src/word_counter.cpp.obj
|| C:\PROGRA~1\...\cl.exe  /nologo /TP ...
src\word_counter.cpp|41 error 2065| 'word_totl_': undeclared identifier
|| ninja: build stopped: subcommand failed.
```

`:make` と違って、カーソルはエラーの場所へ移動しません。ビルドが終わるのは、別のファイルを読んだり書いたりしている最中かもしれず、そのときにカーソルが勝手に動くと困るからです。quickfix のウィンドウでエラーの行に移って `<Enter>` を押すか、元のウィンドウで `]q` を押すと、エラーの場所へ移ります。

`word_totl_` を `word_total_` に戻して、もう一度 `<leader>m` を押します。今度は `ビルドが終わりました` と出ます。読み取れるエラーが無いので、quickfix のウィンドウは開きません（開いていれば、`:cwindow` が閉じます）。

### プリセットを選び直す、止める

1. `<leader>M`（`:CxxPreset`）を押し、`2`（MSVC Release）を選びます。`release` の configure は初めてなので、コンパイラーを調べるのに数秒かかります。
2. その数秒のうちに、`:CxxBuildStop` を実行します。`cxxkit: ビルドを止めました` と出ます。
3. `:CxxkitInfo` を実行すると、プリセットは `debug` のままです。configure が成功する前に止めたので、プリセットは変わっていません。
4. もう一度 `<leader>M` で `2` を選び、今度は最後まで待ちます。`cxxkit: プリセットを release にしました` と出ます。
5. `<leader>m` を 2 回続けて押します。2 回目は `cxxkit: ビルドの途中です。止めるときは :CxxBuildStop を実行してください` と出て、ビルドは 1 つだけ動きます。

一覧の `release` の前に、今選んでいる印の `*` が付いていることも確かめてください。

### CMakeLists.txt から

`CMakeLists.txt` を開いて `<leader>m` を押します。`:CxxBuild` は `plugin\cxxkit.lua` で作ったコマンドなので、C++ のバッファでなくても使えます。プロジェクトのフォルダーは、開いている `CMakeLists.txt` から見つかります。

### Git に記録する

```powershell
cd $env:USERPROFILE\src\cxxkit.nvim
git add .
git commit -m ":CxxPreset、:CxxBuild、:CxxBuildStop を加える"
```

## 33.7 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `cxxkit: cmake が見つかりません` と出る | Neovim を Developer PowerShell 以外から起動している。Developer PowerShell for VS 2026 から起動する（第23章） |
| `cxxkit: CMakePresets.json のあるフォルダーが見つかりません` と出る | 今のバッファのファイルが、`CMakePresets.json` のあるフォルダーの中にない。名前の無いバッファや quickfix のウィンドウでは、Neovim のカレントディレクトリーから探すので、`:pwd` で確かめる |
| `cxxkit: CMakePresets.json を読めません: ...` と出る | JSON の書き方の誤り。最後の要素のうしろのカンマと、`//` のコメントは JSON では使えない。メモを残したいときは、`version` を 10 以上（CMake 3.31 以降）にしたうえで、`"$comment"` という項目に書く（cmake-presets(7)） |
| `cxxkit: ビルドのプリセットがありません` と出る | `buildPresets` が無いか、すべて `hidden` か、`configurePreset` の名前が configure のプリセットに無い |
| 一覧から選ぶと configure に失敗する | そのプリセットに `condition` があり、今の環境では使えない。33.2 節のとおり、`presets.lua` は `condition` を読まない。`:copen` で CMake のメッセージを確かめる |
| quickfix のメッセージが文字化けする | MSVC を英語にしている（`env = { VSLANG = "1033" }` など）ときは問題ないはず。clang-cl は、エラーの行のソースをそのまま出すので、ソースに日本語のコメントがあると、その行が化けることがある。clang-cl を主に使うなら `encoding = ""` にする |
| ビルドは失敗するのに、エラーの場所に移れない | 出力の行が `errorformat` に合っていない。`:copen` で、`||` で始まる行のどれがエラーかを確かめ、`build.errorformat` に書式を加える（第23章の 23.2 節） |
| `:CxxBuildStop` のあと、すぐにビルドすると失敗する | 止めたのは `cmake` のプロセスで、Ninja やコンパイラーが残っていることがある。少し待ってからビルドし直す |
| 変更したのに、古い内容でビルドされる | 名前の無いバッファがあり、`:wall` が途中で止まった。`:ls` で確かめて保存するか閉じる |

## まとめ

- `vim.json.decode()` で JSON を Lua のテーブルにできます。`luanil` で `null` を `nil` にし、書きかけのファイルに備えて `pcall()` で包みます。
- `CMakePresets.json` の受け継ぎでは、`name`、`hidden`、`inherits`、`description`、`displayName` は受け継がれません。値が無ければ `inherits` の先を前から順に探します。
- `vim.async` では、`async.await(3, vim.ui.select, ...)` や `async.await(3, vim.system, ...)` のように、終わったときの関数を受け取る関数を、上から順に待てます。`vim.system()` を待ったあとは `async.await(vim.schedule)` で API を呼べる場面に移ります。
- タスクのエラーは `:on_complete()` で受け取ります。`:close()` で止めたタスクは `"closed"` で終わり、待っていた `vim.system()` のプロセスも止まります。
- `vim.system()` の `stdout` と `stderr` に関数を渡すと、出力をそのつど受け取れます。かたまりは行の区切りと関係ないので、残りをとっておいて行に分けます。
- `setqflist()` の `lines` と `efm` で、行を errorformat で読み取って quickfix リストに足せます。リストは `id` で指定します。
- プロジェクト全体にかかわるコマンドは `plugin\` で、どのバッファでも使えるように作ります。

次の章では、ビルドした GoogleTest のテストを cxxkit.nvim から動かし、結果をソースの横に表示します。

## 練習問題

1. `presets.lua` で、`include` に書かれたファイルも読むようにするには、どうすればよいでしょうか。
2. `:CxxBuild` に、ビルドするターゲットを引数で渡せるようにしてください（たとえば `:CxxBuild textkit_tests`）。（ヒント：`cmake --build --preset debug --target textkit_tests`、`nvim_create_user_command()` の `nargs`）
3. `:make` と同じく、ビルドが終わってエラーがあれば、最初のエラーの場所へ移動するようにするには、どう変えればよいでしょうか。この章でそうしなかった理由も考えてください。
4. `line_reader()` を 1 つだけ作って、`stdout` と `stderr` の両方に同じ関数を渡すと、何が起きることがありますか。
5. ビルドの途中であることを、ステータスラインに表示するには、どうすればよいでしょうか。

（答えの例：1. `M.load()` でファイルを `decode()` したあと、`data.include` の各パスを、そのファイルのフォルダーからの相対パスとして読み、`decode()` して `files` に加える関数を作る。取り込んだファイルがさらに `include` を持つことがあるので、同じ関数を呼び返す。同じファイルを 2 回読まないよう、読んだパスを `vim.fs.normalize()` してテーブルに覚えておく。`include` を読んだ結果を、取り込んだ側のファイルより前に `files` に入れると、受け継ぎの表が作りやすい／2. `nvim_create_user_command()` の設定に `nargs = "?"` を加え、関数で `args.fargs[1]` を受け取って `M.build(target)` に渡す。`build()` の中で、`target` があれば `cmd` に `"--target"` と `target` を加える。キーマップの `<Plug>(CxxBuild)` は引数なしのまま／3. `build()` の `if errors > 0 then` の中で、`vim.cmd.cwindow()` のあとに `vim.cmd.cfirst()` を加える。ただし、ビルドは裏で動いているので、終わったときに利用者が別のファイルを編集している最中かもしれない。そこで勝手にカーソルを動かすと、打っている文字が別の場所に入るおそれがあるので、この章では移動しない／4. 2 つのパイプから届くかたまりの順は決まっていないので、`stdout` の行の途中の残りに、`stderr` のかたまりがつながってしまい、2 つの行が混ざった 1 行ができることがある。残りはパイプごとに持つ必要がある／5. `start()` でタスクを始めたときと終わったときに、`vim.cmd.redrawstatus()` を呼ぶ。`build.lua` に、`running` に今のプロジェクトのタスクがあれば `"ビルド中"` を、無ければ空の文字列を返す関数 `M.status()` を作り、ステータスラインに `%{v:lua.require'cxxkit.build'.status()}` を加える。公開の関数にするなら、`require("cxxkit")` から呼べるようにして、ヘルプにも書く）

## 参照した情報源

- `:help vim.json`、`:help vim.json.decode()`（`luanil`、`null` を `vim.NIL` にすること）、`:help vim.NIL`、`:help readfile()`、`:help uv.fs_stat()`、`:help vim.fs.joinpath()`
- CMake のドキュメント「cmake-presets(7)」（`CMakeUserPresets.json` が `CMakePresets.json` を暗に取り込むこと、Git に入れないこと、`inherits` が文字列でもリストでもよいこと、`name`、`hidden`、`inherits`、`description`、`displayName` は受け継がないこと、前にあるプリセットの値を使うこと、`include` が版 4、`condition` が版 3、`$comment` が版 10 からであること）。CMake のドキュメント「cmake(1)」の `--preset`（`CMakePresets.json` は最上位の `CMakeLists.txt` と同じフォルダーに置くこと）、`cmake --build --preset`
- `:help lua-async`、`:help vim.async.run()`、`:help vim.async.await()`（呼び出しの引数をそのまま返すこと）、`:help vim.async.Closable`、`:help Task:close()`、`:help Task:on_complete()`、`:help Task:raise_on_error()`、`:help Task:traceback()`
- `:help vim.system()`（`stdout`、`stderr` に関数を渡す形、`cwd`、`env`）、`:help SystemObj:close()`（`vim.async.Closable` であること）、Neovim 0.13 の `runtime/lua/vim/_core/system.lua`（関数を渡したときは `text` の改行の変換が働かないこと、出力の終わりに `nil` で呼ばれること）、`runtime/lua/vim/async/_core.lua`（止めたタスクが `"closed"` で終わること）
- `:help vim.ui.select()`、Neovim 0.13 の `runtime/lua/vim/ui.lua`（付属の版が `inputlist()` で `番号: 項目` の一覧を出すこと）
- `:help setqflist()`（`" "` と `"a"`、`nr` の `"$"`、`id`、`lines`、`efm`、`title`）、`:help getqflist()`、`:help quickfix-ID`、`:help quickfix-stack`、`:help :chistory`、`:help :cwindow`、`:help :copen`、`:help :cfirst`、`:help errorformat-multi-line`
- `:help vim.iconv()`、`:help 'makeencoding'`（`char`）、Neovim 0.13 の `src/nvim/lua/stdlib.c` と `src/nvim/mbyte.c`（`vim.iconv()` が `'makeencoding'` と同じ変換の仕組みを使うこと）
- `:help vim.tbl_deep_extend()`（リストは重ねずに置き換えること）、`:help vim.islist()`、`:help vim.validate()`
- `:help nvim_create_user_command()`、`:help <Plug>`、`:help :wall`、`:help :redrawstatus`
