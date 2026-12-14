# 付録F cxxkit.nvim の全ソース

> **この付録のねらい**：第5部から第7部で作ったプラグイン cxxkit.nvim の、第41章で 1.0.0 として公開した時点のファイルをすべて載せます。ファイルごとに、書いた章と書き換えた章を示します。

本文では、機能を 1 つずつ足しながら、前に書いたファイルも何度も書き換えました。この付録のファイルは、その最後の形です。本書のサンプルの `samples/cxxkit.nvim/ch41` と同じものです。第42章から第44章では cxxkit.nvim を変えていません。

## F.1 フォルダーの構成

```text
cxxkit.nvim\
├── .gitignore
├── CHANGELOG.md
├── DESIGN.md
├── LICENSE
├── README.md
├── .github\
│   └── workflows\
│       └── test.yml
├── doc\
│   └── cxxkit.txt
├── ftplugin\
│   └── c.lua
├── lua\
│   └── cxxkit\
│       ├── build.lua
│       ├── config.lua
│       ├── define.lua
│       ├── format.lua
│       ├── funclines.lua
│       ├── header.lua
│       ├── health.lua
│       ├── init.lua
│       ├── log.lua
│       ├── lsp.lua
│       ├── presets.lua
│       ├── project.lua
│       ├── switch.lua
│       ├── test.lua
│       ├── tidy.lua
│       └── ui.lua
├── plugin\
│   └── cxxkit.lua
├── queries\
│   └── cpp\
│       └── cxxkit_define.scm
├── scripts\
│   └── minimal_init.lua
└── tests\
    ├── helpers.lua
    ├── test_commands.lua
    ├── test_define.lua
    ├── test_presets.lua
    ├── test_startup.lua
    └── test_tidy.lua
```

どのフォルダーが何のために読まれるかは、第26章で説明しました。`plugin\` は起動のたびに、`ftplugin\` は C と C++ のファイルを開いたときに、`lua\` の下は `require()` されたときに読まれます。

## F.2 ファイルの一覧

「書いた章」はそのファイルを初めて作った章、「書き換えた章」はあとで中身を変えた章です。

| ファイル | 役割 | 書いた章 | 書き換えた章 |
|---|---|---|---|
| `plugin/cxxkit.lua` | 入り口。どのバッファでも使うコマンドを作る。起動のたびに読まれるので小さく保つ | 26 | 28, 33, 34 |
| `ftplugin/c.lua` | C と C++ のバッファだけで使うコマンドと `<Plug>` のキーマップ | 27 | 28, 29, 30, 31, 32, 34, 35, 36, 37 |
| `lua/cxxkit/init.lua` | 本体。setup() と、各機能への入り口 | 26 | 28, 31, 32, 33, 34, 35, 36, 39 |
| `lua/cxxkit/config.lua` | 設定の既定値と、利用者の設定の確かめ | 26 | 29, 31, 33, 35, 36, 39 |
| `lua/cxxkit/log.lua` | 「cxxkit: 」を付けてメッセージを出す | 32 | 39 |
| `lua/cxxkit/project.lua` | プロジェクトのフォルダーを見つけ、プロジェクトごとの状態を覚える | 32 | 35, 39 |
| `lua/cxxkit/ui.lua` | フローティングウィンドウなど、画面に出す部品 | 28 | 39 |
| `lua/cxxkit/switch.lua` | ヘッダーとソースの切り替え | 27 | 28, 31, 32, 36, 37, 39 |
| `lua/cxxkit/header.lua` | ヘッダーの中身を扱う | 28 | 32, 39 |
| `lua/cxxkit/funclines.lua` | 関数ごとの行数を行末に表示する（extmark） | 29 | 30, 31, 32, 39 |
| `lua/cxxkit/format.lua` | clang-format で、Neovim を止めずに整形する | 30 | 32, 39 |
| `lua/cxxkit/presets.lua` | CMakePresets.json と CMakeUserPresets.json を読む | 33 | 34, 39 |
| `lua/cxxkit/build.lua` | プリセットを選んで configure とビルドを行い、quickfix に入れる | 33 | 34, 39 |
| `lua/cxxkit/test.lua` | GoogleTest のテストを動かし、結果をソースの横と quickfix に出す | 34 | 35, 39 |
| `lua/cxxkit/tidy.lua` | clang-tidy の結果を診断として出す | 35 | 39 |
| `lua/cxxkit/lsp.lua` | clangd 独自の問い合わせ | 36 | 39 |
| `lua/cxxkit/define.lua` | 宣言から定義の雛形を作る（Tree-sitter） | 37 | 39 |
| `queries/cpp/cxxkit_define.scm` | `:CxxDefine` が使う Tree-sitter のクエリ | 37 | なし |
| `lua/cxxkit/health.lua` | `:checkhealth cxxkit` | 31 | 33, 34, 35, 36, 37 |
| `doc/cxxkit.txt` | `:help cxxkit` のヘルプ | 31 | 32, 33, 34, 35, 36, 37, 39 |
| `scripts/minimal_init.lua` | テストのときの Neovim の設定 | 38 | なし |
| `tests/helpers.lua` | テストで共通に使う関数 | 38 | 39 |
| `tests/test_commands.lua` | コマンドのテスト | 38 | なし |
| `tests/test_define.lua` | 宣言を読む関数のテスト | 38 | なし |
| `tests/test_presets.lua` | プリセットを読む関数のテスト | 38 | なし |
| `tests/test_tidy.lua` | clang-tidy の出力を読む関数のテスト | 38 | なし |
| `tests/test_startup.lua` | 起動の軽さを守るテスト | 40 | なし |
| `.github/workflows/test.yml` | GitHub Actions で Windows と Linux のテストを動かす | 38 | なし |
| `README.md` | GitHub の最初の画面に出る説明 | 41 | なし |
| `CHANGELOG.md` | 版ごとの変更 | 41 | なし |
| `LICENSE` | ライセンス（MIT） | 41 | なし |
| `.gitignore` | Git で記録しないもの | 31 | 38 |
| `DESIGN.md` | 設計メモ | 32 | 33, 34, 35, 36, 37, 38, 39, 40, 41 |

## F.3 動かす前に

1. **置き場所**：`~\src\cxxkit.nvim` に置き、付録E の `lua/my/plugins/cxxkit.lua` で読み込みます（`dev = true`）。GitHub に置いた自分のリポジトリーから入れるときは、`<ユーザー名>` を自分のものに変えて `dev = false` にします（第41章）。
2. **外部のツール**：clangd、clang-format、clang-tidy、CMake、Ninja を使います。ビルドとテストの機能は、Developer PowerShell から起動した Neovim で使います（付録D の D.7）。
3. **ヘルプ**：`dev = true` で読み込んだときは、`:helptags ~/src/cxxkit.nvim/doc` を一度実行すると `:help cxxkit` が引けます（第31章）。
4. **テスト**：cxxkit.nvim のフォルダーで、第38章の手順で `deps\mini.nvim` を取ってきてから動かします。`deps\` は `.gitignore` に入っています。
5. **状態を確かめる**：`:checkhealth cxxkit` で、外部のツールが見つかるかと設定の誤りを調べられます。

## F.4 入り口

### plugin/cxxkit.lua

入り口。どのバッファでも使うコマンドを作る。起動のたびに読まれるので小さく保つ。（第26章、書き換え：第28章、第33章、第34章）

```lua
-- cxxkit.nvim の入り口。起動のたびに実行されるので、小さく保つ

-- 2 回読み込まないようにする。利用者が先に true にすれば、読み込みを止められる
if vim.g.loaded_cxxkit then
  return
end
vim.g.loaded_cxxkit = true

vim.api.nvim_create_user_command("CxxkitInfo", function()
  require("cxxkit").info()
end, { desc = "cxxkit.nvim の設定と今のファイルの情報を表示する" })

-- ビルドはヘッダーやソース以外（CMakeLists.txt など）からもしたいので、どのバッファでも使えるコマンドにする
vim.api.nvim_create_user_command("CxxPreset", function()
  require("cxxkit.build").select()
end, { desc = "CMake のビルドのプリセットを選んで、configure をする" })

vim.api.nvim_create_user_command("CxxBuild", function()
  require("cxxkit.build").build()
end, { desc = "選んであるプリセットで、裏でビルドする" })

vim.api.nvim_create_user_command("CxxBuildStop", function()
  require("cxxkit.build").stop()
end, { desc = "動いている configure、ビルド、テストを止める" })

vim.api.nvim_create_user_command("CxxTest", function()
  require("cxxkit.test").run_all()
end, { desc = "ビルドしてから、テストを全部動かす" })

vim.keymap.set("n", "<Plug>(CxxBuild)", function()
  require("cxxkit.build").build()
end, { desc = "選んであるプリセットで、裏でビルドする" })

vim.keymap.set("n", "<Plug>(CxxTest)", function()
  require("cxxkit.test").run_all()
end, { desc = "ビルドしてから、テストを全部動かす" })
```

### ftplugin/c.lua

C と C++ のバッファだけで使うコマンドと `<Plug>` のキーマップ。（第27章、書き換え：第28章、第29章、第30章、第31章、第32章、第34章、第35章、第36章、第37章）

```lua
-- C と C++ のバッファで使うコマンドとキーマップを作る

vim.api.nvim_buf_create_user_command(0, "CxxSwitch", function()
  require("cxxkit.switch").switch()
end, { desc = "ヘッダーとソースを切り替える" })

vim.keymap.set("n", "<Plug>(CxxSwitch)", function()
  require("cxxkit.switch").switch()
end, { buf = 0, desc = "ヘッダーとソースを切り替える" })

vim.api.nvim_buf_create_user_command(0, "CxxPragmaOnce", function()
  require("cxxkit.header").add_pragma_once(0)
end, { desc = "ヘッダーの先頭に #pragma once を入れる" })

-- :CxxFuncLines の引数。word が引数、menu が補完のときに横に出る説明
local funclines_args = {
  { word = "on", menu = "表示する" },
  { word = "off", menu = "消す" },
  { word = "toggle", menu = "切り替える（引数を省いたとき）" },
}

vim.api.nvim_buf_create_user_command(0, "CxxFuncLines", function(args)
  local funclines = require("cxxkit.funclines")
  local action = args.fargs[1] or "toggle"
  if action == "on" then
    funclines.enable(0)
  elseif action == "off" then
    funclines.disable(0)
  elseif action == "toggle" then
    funclines.toggle(0)
  else
    require("cxxkit.log").error("引数は on、off、toggle のどれかです")
  end
end, {
  nargs = "?",
  complete = function(arglead)
    -- 打ちかけの部分で始まる候補だけを返す
    return vim.tbl_filter(function(item)
      return vim.startswith(item.word, arglead)
    end, funclines_args)
  end,
  desc = "関数ごとの行数の表示を切り替える（on / off / toggle）",
})

vim.keymap.set("n", "<Plug>(CxxFuncLines)", function()
  require("cxxkit.funclines").toggle(0)
end, { buf = 0, desc = "関数ごとの行数の表示を切り替える" })

-- :CxxTidy の引数。word が引数、menu が補完のときに横に出る説明
local tidy_args = {
  { word = "run", menu = "調べる（引数を省いたとき）" },
  { word = "clear", menu = "結果を消す" },
}

vim.api.nvim_buf_create_user_command(0, "CxxTidy", function(args)
  local action = args.fargs[1] or "run"
  if action == "run" then
    require("cxxkit.tidy").run(0)
  elseif action == "clear" then
    require("cxxkit.tidy").clear(0)
  else
    require("cxxkit.log").error("引数は run か clear です")
  end
end, {
  nargs = "?",
  complete = function(arglead)
    return vim.tbl_filter(function(item)
      return vim.startswith(item.word, arglead)
    end, tidy_args)
  end,
  desc = "clang-tidy で調べて、結果を診断として出す（run / clear）",
})

vim.keymap.set("n", "<Plug>(CxxTidy)", function()
  require("cxxkit.tidy").run(0)
end, { buf = 0, desc = "clang-tidy で調べて、結果を診断として出す" })

-- 保存したら clang-tidy で調べる。tidy.on_save は、保存のたびに確かめる
-- （setup() であとから変えても効くように）
local tidy_group = vim.api.nvim_create_augroup("cxxkit.tidy.save", { clear = false })
-- このバッファの古い登録を消してから作る（ファイルタイプを設定し直したとき用）
vim.api.nvim_clear_autocmds({ group = tidy_group, buf = 0 })
vim.api.nvim_create_autocmd("BufWritePost", {
  group = tidy_group,
  buf = 0,
  desc = "保存したら clang-tidy で調べる（tidy.on_save）",
  callback = function(args)
    if require("cxxkit.config").options.tidy.on_save then
      require("cxxkit.tidy").run(args.buf, true)
    end
  end,
})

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

-- カーソルの位置の関数の宣言から、対になるソースに定義の雛形を作る
vim.api.nvim_buf_create_user_command(0, "CxxDefine", function()
  require("cxxkit.define").define()
end, { desc = "関数の宣言から、ソースに定義の雛形を作る" })

vim.keymap.set("n", "<Plug>(CxxDefine)", function()
  require("cxxkit.define").define()
end, { buf = 0, desc = "関数の宣言から、ソースに定義の雛形を作る" })

vim.api.nvim_buf_create_user_command(0, "CxxFormat", function()
  require("cxxkit.format").format(0)
end, { desc = "clang-format でバッファを整形する" })

-- カーソルのあるテストを動かす。テストはソースの中にあるので、このコマンドはバッファごとに作る
vim.api.nvim_buf_create_user_command(0, "CxxTestNearest", function()
  require("cxxkit.test").run_nearest()
end, { desc = "ビルドしてから、カーソルのあるテストだけを動かす" })

vim.keymap.set("n", "<Plug>(CxxTestNearest)", function()
  require("cxxkit.test").run_nearest()
end, { buf = 0, desc = "ビルドしてから、カーソルのあるテストだけを動かす" })
```

## F.5 本体と共通の部品

### lua/cxxkit/init.lua

本体。setup() と、各機能への入り口。（第26章、書き換え：第28章、第31章、第32章、第33章、第34章、第35章、第36章、第39章）

```lua
-- cxxkit.nvim の本体
local M = {}

-- 利用者の設定を受け取る。呼ばなくても、既定の設定で動く
---@param opts? cxxkit.Options
function M.setup(opts)
  require("cxxkit.config").setup(opts)
end

-- 今の設定と、今のファイルについてわかることを、フローティングウィンドウに表示する
function M.info()
  local options = require("cxxkit.config").options
  local lines = {
    "ヘッダーの拡張子：" .. table.concat(options.header_extensions, ", "),
    "ソースの拡張子：" .. table.concat(options.source_extensions, ", "),
    "入らないフォルダー：" .. table.concat(options.skip_dirs, ", "),
  }

  local path = vim.api.nvim_buf_get_name(0)
  if path ~= "" then
    table.insert(lines, "")
    table.insert(lines, "今のファイル：" .. vim.fs.basename(path))
    local root = require("cxxkit.project").root(path)
    table.insert(lines, "プロジェクト：" .. (root or "（見つかりません）"))
    if root then
      local preset = require("cxxkit.project").state(root).preset
      table.insert(lines, "ビルドのプリセット：" .. (preset and preset.name or "（まだ選んでいません）"))
      local results = require("cxxkit.project").state(root).test_results
      if results then
        local counts = { passed = 0, failed = 0, skipped = 0 }
        for _, r in pairs(results) do
          counts[r.status] = counts[r.status] + 1
        end
        table.insert(lines, ("テストの結果：成功 %d、失敗 %d、飛ばした %d"):format(counts.passed, counts.failed, counts.skipped))
      end
    end
    table.insert(lines, ("clang-tidy の診断：%d 件"):format(require("cxxkit.tidy").count(0)))
    local clangd = require("cxxkit.lsp").clangd(0)
    table.insert(lines, "clangd：" .. (clangd and "つながっています" or "つながっていません"))
    for _, p in ipairs(require("cxxkit.switch").find_counterparts(path)) do
      table.insert(lines, "対になるファイル：" .. (vim.fs.relpath(vim.uv.cwd(), p) or p))
    end
  end

  require("cxxkit.ui").float(lines, { title = "cxxkit" })
end

return M
```

### lua/cxxkit/config.lua

設定の既定値と、利用者の設定の確かめ。（第26章、書き換え：第29章、第31章、第33章、第35章、第36章、第39章）

```lua
-- cxxkit.nvim の設定
local M = {}

--- 今の設定。どの項目にも値がある
---@class cxxkit.Config
---@field header_extensions string[] ヘッダーとみなす拡張子
---@field source_extensions string[] ソースとみなす拡張子
---@field skip_dirs string[] 対になるファイルを探すとき、中に入らないフォルダーの名前
---@field switch_with_clangd boolean clangd がつながっていれば、対になるファイルを clangd に尋ねる
---@field long_function_lines integer これより行数の多い関数を、目立つ色で表示する
---@field build cxxkit.Config.Build :CxxPreset と :CxxBuild の設定
---@field tidy cxxkit.Config.Tidy :CxxTidy の設定

---@class cxxkit.Config.Build
---@field errorformat string[] 出力からエラーの場所を読み取る errorformat
---@field encoding string 出力の文字コード
---@field env table<string, string> cmake に加える環境変数

---@class cxxkit.Config.Tidy
---@field args string[] clang-tidy に加える引数
---@field on_save boolean 保存するたびに clang-tidy で調べる
---@field timeout integer これより長くかかったら止める（ミリ秒）

--- 利用者が setup() に渡す設定。書かなかった項目は既定の設定のまま
---@class cxxkit.Options
---@field header_extensions? string[] ヘッダーとみなす拡張子
---@field source_extensions? string[] ソースとみなす拡張子
---@field skip_dirs? string[] 対になるファイルを探すとき、中に入らないフォルダーの名前
---@field switch_with_clangd? boolean clangd がつながっていれば、対になるファイルを clangd に尋ねる
---@field long_function_lines? integer これより行数の多い関数を、目立つ色で表示する
---@field build? cxxkit.Options.Build :CxxPreset と :CxxBuild の設定
---@field tidy? cxxkit.Options.Tidy :CxxTidy の設定

---@class cxxkit.Options.Build
---@field errorformat? string[] 出力からエラーの場所を読み取る errorformat
---@field encoding? string 出力の文字コード。"char" は Windows の既定の文字コード、"" なら変換しない
---@field env? table<string, string> cmake に加える環境変数

---@class cxxkit.Options.Tidy
---@field args? string[] clang-tidy に加える引数
---@field on_save? boolean true にすると、保存するたびに clang-tidy で調べる
---@field timeout? integer これより長くかかったら止める（ミリ秒）

-- 既定の設定
---@type cxxkit.Config
M.defaults = {
  -- ヘッダーとみなす拡張子（第27章で使う）
  header_extensions = { "h", "hpp", "hxx", "hh" },
  -- ソースとみなす拡張子（第27章で使う）
  source_extensions = { "cpp", "cxx", "cc", "c" },
  -- 対になるファイルを探すとき、中に入らないフォルダーの名前（第31章で使う）
  skip_dirs = { "build", "out" },
  -- clangd がつながっていれば、対になるファイルを clangd に尋ねる（第36章で使う）
  switch_with_clangd = true,
  -- これより行数の多い関数を、目立つ色で表示する（第29章で使う）
  long_function_lines = 40,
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
  -- :CxxTidy の設定（第35章で使う）
  tidy = {
    -- clang-tidy に加える引数。たとえば { "--checks=-*,modernize-*" }
    args = {},
    -- true にすると、C と C++ のファイルを保存するたびに clang-tidy で調べる
    on_save = false,
    -- これより長くかかったら止める（ミリ秒）
    timeout = 60000,
  },
}

-- 今の設定。setup() を呼ばなくても、既定の設定で動く
---@type cxxkit.Config
M.options = vim.deepcopy(M.defaults)

-- 利用者が setup() に渡した設定。ヘルスチェックで使う
---@type cxxkit.Options
M.user_opts = {}

-- 文字列のリストかを確かめる。違っていればエラーにする
---@param name string エラーのメッセージに出す名前
---@param value any
local function validate_string_list(name, value)
  vim.validate(name, value, "table")
  for i, item in ipairs(value) do
    vim.validate(("%s[%d]"):format(name, i), item, "string")
  end
end

-- 設定の値を 1 つずつ確かめる。違っていればエラーにする
---@param options cxxkit.Config
function M.validate(options)
  validate_string_list("opts.header_extensions", options.header_extensions)
  validate_string_list("opts.source_extensions", options.source_extensions)
  validate_string_list("opts.skip_dirs", options.skip_dirs)
  vim.validate("opts.switch_with_clangd", options.switch_with_clangd, "boolean")
  vim.validate("opts.long_function_lines", options.long_function_lines, function(n)
    return type(n) == "number" and n >= 1 and n % 1 == 0
  end, "integer >= 1")

  vim.validate("opts.build", options.build, "table")
  validate_string_list("opts.build.errorformat", options.build.errorformat)
  vim.validate("opts.build.encoding", options.build.encoding, "string")
  vim.validate("opts.build.env", options.build.env, "table")

  vim.validate("opts.tidy", options.tidy, "table")
  validate_string_list("opts.tidy.args", options.tidy.args)
  vim.validate("opts.tidy.on_save", options.tidy.on_save, "boolean")
  vim.validate("opts.tidy.timeout", options.tidy.timeout, function(n)
    return type(n) == "number" and n >= 1 and n % 1 == 0
  end, "integer >= 1")
end

-- 利用者の設定を、既定の設定に重ねる
---@param opts? cxxkit.Options
function M.setup(opts)
  opts = opts or {}
  vim.validate("opts", opts, "table")
  local options = vim.tbl_deep_extend("force", vim.deepcopy(M.defaults), opts) --[[@as cxxkit.Config]]
  -- 確かめてから入れ替える。間違っていれば、前の設定のまま残る
  M.validate(options)
  M.options = options
  M.user_opts = opts
end

return M
```

### lua/cxxkit/log.lua

「cxxkit: 」を付けてメッセージを出す。（第32章、書き換え：第39章）

```lua
-- cxxkit.nvim のメッセージを出す。どのメッセージにも「cxxkit: 」を付ける
local M = {}

---@param msg string
---@param level integer vim.log.levels の値
local function notify(msg, level)
  vim.notify("cxxkit: " .. msg, level)
end

-- 知らせるだけのメッセージ
---@param msg string
function M.info(msg)
  notify(msg, vim.log.levels.INFO)
end

-- 処理はしたが、気をつけてほしいこと。または、処理をしなかった理由
---@param msg string
function M.warn(msg)
  notify(msg, vim.log.levels.WARN)
end

-- 処理が失敗したこと
---@param msg string
function M.error(msg)
  notify(msg, vim.log.levels.ERROR)
end

return M
```

### lua/cxxkit/project.lua

プロジェクトのフォルダーを見つけ、プロジェクトごとの状態を覚える。（第32章、書き換え：第35章、第39章）

```lua
-- プロジェクトのフォルダーを見つけ、プロジェクトごとの状態を覚えておく
local M = {}

--- プロジェクトごとの状態
---@class cxxkit.ProjectState
---@field preset? cxxkit.Preset 選んだビルドのプリセット（第33章）
---@field tests? cxxkit.TestCase[] 見つけたテストの一覧（第34章）
---@field test_results? table<string, cxxkit.TestResult> テストの名前から結果を引く表（第34章）

-- プロジェクトのフォルダーの目印。前にあるものから順に探す
local markers = { "CMakePresets.json", ".git" }

-- source（ファイルのパスか、バッファの番号）が属するプロジェクトのフォルダーを返す
-- 見つからなければ nil
---@param source string|integer ファイルのパスか、バッファの番号
---@return string?
function M.root(source)
  return vim.fs.root(source, markers)
end

-- ファイルのパスを、比べられる形にする（第34章の test.lua から移した）
-- \ を / にそろえ、Windows では大文字と小文字を区別しないので小文字にそろえる
---@param path string
---@return string
function M.path_key(path)
  path = vim.fs.normalize(path)
  if vim.fn.has("win32") == 1 then
    path = path:lower()
  end
  return path
end

-- プロジェクトのフォルダーごとの状態。キーはフォルダーのパス
---@type table<string, cxxkit.ProjectState>
local states = {}

-- root のプロジェクトの状態のテーブルを返す。初めてなら空のテーブルを作る
---@param root string
---@return cxxkit.ProjectState
function M.state(root)
  root = vim.fs.normalize(root)
  if not states[root] then
    states[root] = {}
  end
  return states[root]
end

return M
```

### lua/cxxkit/ui.lua

フローティングウィンドウなど、画面に出す部品。（第28章、書き換え：第39章）

```lua
-- 画面に表示する部品
local M = {}

-- lines を、画面の中央のフローティングウィンドウに表示する。q か <Esc> で閉じる
---@param lines string[] 表示する行
---@param opts? { title?: string } title はウィンドウの枠に出す名前
---@return integer buf 表示に使ったバッファ
---@return integer win 開いたウィンドウ
function M.float(lines, opts)
  opts = opts or {}

  -- 表示するためだけのバッファ（スクラッチバッファ）を作る
  local buf = vim.api.nvim_create_buf(false, true)
  vim.api.nvim_buf_set_lines(buf, 0, -1, false, lines)
  vim.bo[buf].modifiable = false
  vim.bo[buf].bufhidden = "wipe"

  -- 大きさは中身に合わせ、画面からはみ出さないようにする
  local width = 1
  for _, line in ipairs(lines) do
    width = math.max(width, vim.fn.strdisplaywidth(line))
  end
  width = math.min(width, vim.o.columns - 4)
  local height = math.max(1, math.min(#lines, vim.o.lines - 4))

  local win = vim.api.nvim_open_win(buf, true, {
    relative = "editor",
    row = math.floor((vim.o.lines - height) / 2),
    col = math.floor((vim.o.columns - width) / 2),
    width = width,
    height = height,
    style = "minimal",
    -- 'winborder' が空（既定）なら角の丸い枠、設定されていればそれに従う
    border = vim.o.winborder == "" and "rounded" or nil,
    title = opts.title and (" " .. opts.title .. " ") or nil,
    title_pos = opts.title and "center" or nil,
  })

  local function close()
    if vim.api.nvim_win_is_valid(win) then
      vim.api.nvim_win_close(win, true)
    end
  end
  vim.keymap.set("n", "q", close, { buf = buf, nowait = true, desc = "閉じる" })
  vim.keymap.set("n", "<Esc>", close, { buf = buf, nowait = true, desc = "閉じる" })
  -- ほかのウィンドウへ移ったら閉じる
  vim.api.nvim_create_autocmd("BufLeave", {
    buf = buf,
    once = true,
    callback = function()
      vim.schedule(close)
    end,
  })

  return buf, win
end

return M
```

## F.6 ファイルを行き来する・読む

### lua/cxxkit/switch.lua

ヘッダーとソースの切り替え。（第27章、書き換え：第28章、第31章、第32章、第36章、第37章、第39章）

```lua
-- ヘッダーとソースを切り替える
local M = {}

-- プロジェクトの中を探すときに、入らないフォルダーを決める
-- 「.」で始まるフォルダーと、設定の skip_dirs にある名前のフォルダーには入らない
local function should_descend(dir)
  local base = vim.fs.basename(dir)
  local skip_dirs = require("cxxkit.config").options.skip_dirs
  return base:sub(1, 1) ~= "." and not vim.list_contains(skip_dirs, base)
end

-- path の拡張子から、対になるファイルの拡張子の一覧を決める。決められなければ nil
local function targets_for(path)
  local options = require("cxxkit.config").options
  local ext = vim.fs.ext(path):lower()
  if vim.list_contains(options.header_extensions, ext) then
    return options.source_extensions
  elseif vim.list_contains(options.source_extensions, ext) then
    return options.header_extensions
  end
  return nil
end

-- path と対になるファイルを探し、見つかったパスの一覧を返す
---@param path string
---@return string[]
function M.find_counterparts(path)
  local targets = targets_for(path)
  if not targets then
    return {}
  end

  -- 探すファイル名（小文字）の集合を作る
  local stem = vim.fn.fnamemodify(path, ":t:r")
  local wanted = {}
  for _, e in ipairs(targets) do
    wanted[(stem .. "." .. e):lower()] = true
  end

  -- 1. 同じフォルダー
  local found = {}
  local dir = vim.fs.dirname(path)
  for _, e in ipairs(targets) do
    local candidate = vim.fs.joinpath(dir, stem .. "." .. e)
    if vim.uv.fs_stat(candidate) then
      table.insert(found, candidate)
    end
  end
  if #found > 0 then
    return found
  end

  -- 2. プロジェクトのフォルダーの中
  local root = require("cxxkit.project").root(path)
  if not root then
    return found
  end
  for name, type in vim.fs.dir(root, { depth = 10, skip = should_descend }) do
    if type == "file" and wanted[vim.fs.basename(name):lower()] then
      table.insert(found, vim.fs.joinpath(root, name))
    end
  end
  table.sort(found)
  return found
end

-- path のファイルを、今のウィンドウで開く（:CxxDefine も使う）
---@param path string
function M.open(path)
  local buf = vim.fn.bufadd(vim.fs.normalize(path))
  vim.bo[buf].buflisted = true
  vim.cmd.buffer(buf)
end

-- 表示用に、今の作業フォルダーから数えたパスにする
local function display_path(path)
  return vim.fs.relpath(vim.uv.cwd(), path) or path
end

-- 対になるファイルが無いときに、作るファイルの名前を尋ねて開く
local function ask_new(path)
  local targets = targets_for(path)
  if not targets then
    require("cxxkit.log").warn(
      ("拡張子 %s は、header_extensions にも source_extensions にもありません"):format(vim.fs.ext(path))
    )
    return
  end

  local stem = vim.fn.fnamemodify(path, ":t:r")
  local default = vim.fs.joinpath(vim.fs.dirname(path), stem .. "." .. targets[1])

  vim.ui.input({
    prompt = "対になるファイルがありません。作るファイル: ",
    default = display_path(default),
    completion = "file",
  }, function(input)
    if not input or input == "" then
      return -- <Esc> で取り消したか、何も入力しなかった
    end
    local is_new = vim.uv.fs_stat(input) == nil
    M.open(input)
    local header = require("cxxkit.header")
    if is_new and header.is_header(input) then
      header.add_pragma_once(0)
    end
  end)
end

-- ファイル名を頼りに、path と対になるファイルを探して開く（第27章、第28章）
local function switch_by_name(path)
  local found = M.find_counterparts(path)
  if #found == 0 then
    ask_new(path)
  elseif #found == 1 then
    M.open(found[1])
  else
    vim.ui.select(found, {
      prompt = "開くファイルを選んでください",
      format_item = display_path,
      kind = "cxxkit.switch",
    }, function(choice)
      if choice then
        M.open(choice)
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
        M.open(found)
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

return M
```

### lua/cxxkit/header.lua

ヘッダーの中身を扱う。（第28章、書き換え：第32章、第39章）

```lua
-- ヘッダーの中身を扱う
local M = {}

-- path がヘッダーかどうかを、拡張子で決める
---@param path string
---@return boolean
function M.is_header(path)
  local options = require("cxxkit.config").options
  return vim.list_contains(options.header_extensions, vim.fs.ext(path):lower())
end

-- buf の先頭に #pragma once を入れる
---@param buf integer
function M.add_pragma_once(buf)
  if not M.is_header(vim.api.nvim_buf_get_name(buf)) then
    require("cxxkit.log").warn("ヘッダーではないので、#pragma once を入れません")
    return
  end

  local lines = vim.api.nvim_buf_get_lines(buf, 0, -1, false)

  -- すでにあれば、何もしない
  for _, line in ipairs(lines) do
    if line:match("^%s*#%s*pragma%s+once") then
      require("cxxkit.log").info("#pragma once はすでにあります")
      return
    end
  end

  -- 先頭の // のコメントの行（ライセンスの表示など）を飛ばす
  local row = 0
  while lines[row + 1] and lines[row + 1]:match("^%s*//") do
    row = row + 1
  end

  -- インクルードガード（#ifndef）で始まっていれば、何もしない
  for i = row + 1, #lines do
    if lines[i]:match("%S") then
      if lines[i]:match("^%s*#%s*ifndef") then
        require("cxxkit.log").warn("インクルードガードがあるので、#pragma once を入れません")
        return
      end
      break
    end
  end

  -- 入れる行を作る。前後のコードとの間は 1 行空ける
  local new = { "#pragma once" }
  if row > 0 then
    table.insert(new, 1, "")
  end
  if lines[row + 1] ~= "" then
    table.insert(new, "")
  end
  vim.api.nvim_buf_set_lines(buf, row, row, true, new)
end

return M
```

### lua/cxxkit/funclines.lua

関数ごとの行数を行末に表示する（extmark）。（第29章、書き換え：第30章、第31章、第32章、第39章）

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
---@param buf integer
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

-- 作り直しを遅らせるためのタイマー（バッファごとに 1 つ）
local timers = {}
local delay = 300 -- ミリ秒

-- 0（今のバッファ）を、本当のバッファ番号に直す
local function resolve(buf)
  if buf == 0 then
    return vim.api.nvim_get_current_buf()
  end
  return buf
end

local function refresh_later(buf)
  local timer = timers[buf]
  if not timer then
    timer = vim.uv.new_timer()
    timers[buf] = timer
  end
  -- まだ待っている途中なら、待ち直す
  timer:stop()
  timer:start(delay, 0, vim.schedule_wrap(function()
    if enabled[buf] and vim.api.nvim_buf_is_valid(buf) then
      M.refresh(buf)
    end
  end))
end

-- 表示しているかを返す
---@param buf integer
---@return boolean
function M.is_enabled(buf)
  return enabled[resolve(buf)] == true
end

---@param buf integer
function M.enable(buf)
  buf = resolve(buf)
  -- もう表示していれば何もしない（autocmd を 2 つ作らないため）
  if enabled[buf] then
    return
  end
  if not vim.treesitter.get_parser(buf) then
    require("cxxkit.log").warn("このバッファの言語の Tree-sitter パーサーがありません")
    return
  end
  enabled[buf] = true
  M.refresh(buf)
  -- 変更が止まってから少し待って作り直す（挿入モードの間も）
  vim.api.nvim_create_autocmd({ "TextChanged", "TextChangedI" }, {
    group = group,
    buf = buf,
    callback = function()
      refresh_later(buf)
    end,
  })
  -- バッファが消えたら、後片付けをする
  vim.api.nvim_create_autocmd("BufWipeout", {
    group = group,
    buf = buf,
    callback = function()
      M.disable(buf)
    end,
  })
end

---@param buf integer
function M.disable(buf)
  buf = resolve(buf)
  enabled[buf] = nil
  if timers[buf] then
    timers[buf]:close()
    timers[buf] = nil
  end
  vim.api.nvim_clear_autocmds({ group = group, buf = buf })
  if vim.api.nvim_buf_is_valid(buf) then
    vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
  end
end

-- 表示を切り替える
---@param buf integer
function M.toggle(buf)
  if M.is_enabled(buf) then
    M.disable(buf)
  else
    M.enable(buf)
  end
end

return M
```

### lua/cxxkit/format.lua

clang-format で、Neovim を止めずに整形する。（第30章、書き換え：第32章、第39章）

```lua
-- clang-format でバッファを整形する（Neovim を止めずに）
local M = {}

-- バッファごとに、動いている clang-format を覚えておく
---@type table<integer, vim.SystemObj>
local running = {}

-- バッファ buf を clang-format で整形する。0 なら今のバッファ
---@param buf integer
function M.format(buf)
  if buf == 0 then
    buf = vim.api.nvim_get_current_buf()
  end
  if vim.fn.executable("clang-format") == 0 then
    require("cxxkit.log").error("clang-format が見つかりません")
    return
  end

  -- 前の整形がまだ動いていれば止める
  if running[buf] then
    running[buf]:close()
    running[buf] = nil
  end

  local name = vim.api.nvim_buf_get_name(buf)
  local lines = vim.api.nvim_buf_get_lines(buf, 0, -1, false)
  local tick = vim.api.nvim_buf_get_changedtick(buf)

  local obj
  obj = vim.system({ "clang-format", "--assume-filename=" .. name }, {
    stdin = lines,
    text = true,
    timeout = 10000, -- 10 秒で止める
  }, function(result)
    -- ここは Neovim の API を呼べない場所なので、あとで実行する
    vim.schedule(function()
      if running[buf] ~= obj then
        return -- 新しい整形に置き換えられた
      end
      running[buf] = nil

      if result.code ~= 0 then
        local reason = result.code == 124 and "時間がかかりすぎたので止めました" or result.stderr
        require("cxxkit.log").error("整形できませんでした\n" .. reason)
        return
      end
      if not vim.api.nvim_buf_is_valid(buf) then
        return -- その間にバッファが消された
      end
      if vim.api.nvim_buf_get_changedtick(buf) ~= tick then
        require("cxxkit.log").warn("整形の間にバッファが変わったので、結果を捨てました")
        return
      end

      local new = vim.split(result.stdout, "\n", { plain = true })
      if new[#new] == "" then
        table.remove(new) -- 最後の改行のうしろの、空の要素を除く
      end
      if vim.deep_equal(new, lines) then
        return -- 変わるところが無い
      end
      vim.api.nvim_buf_set_lines(buf, 0, -1, false, new)
    end)
  end)
  running[buf] = obj
end

return M
```

## F.7 ビルドとテスト

### lua/cxxkit/presets.lua

CMakePresets.json と CMakeUserPresets.json を読む。（第33章、書き換え：第34章、第39章）

```lua
-- CMake のプリセットのファイル（CMakePresets.json と CMakeUserPresets.json）を読む
local M = {}

--- 選べるビルドのプリセット
---@class cxxkit.Preset
---@field name string ビルドのプリセットの名前
---@field configure string configure のプリセットの名前
---@field label string 表示する名前
---@field binary_dir? string ビルド用のフォルダー（わからなければ nil）

-- 読むファイル。CMakeUserPresets.json は CMakePresets.json のプリセットを受け継げるので、あとに読む
M.files = { "CMakePresets.json", "CMakeUserPresets.json" }

-- JSON の文字列を Lua のテーブルにする。読めなければ nil とエラーのメッセージを返す
-- 画面やファイルには触れない（第38章でテストする）
---@param text string
---@return table? data
---@return string? err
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
---@param preset table
---@return string[]
local function parents(preset)
  local inherits = preset.inherits
  if type(inherits) == "string" then
    return { inherits }
  end
  return inherits or {}
end

-- preset の key の値を返す。preset に無ければ、inherits の先を前から順に探す
-- by_name は、名前からプリセットを引くテーブル
---@param by_name table<string, table>
---@param preset table
---@param key string
---@param depth? integer 受け継ぎをたどった深さ（中で使う）
---@return any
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

-- binaryDir の値の中の ${...} のマクロを展開し、ビルド用のフォルダーのパスを返す
-- root はプロジェクトのフォルダー、preset_name は configure のプリセットの名前
-- 展開できないマクロ（$env{...} など）があれば nil を返す
---@param value string
---@param root string
---@param preset_name string
---@return string?
function M.expand_binary_dir(value, root, preset_name)
  if value:find("%$%a+{") then
    return nil -- $env{...}、$penv{...}、$vendor{...} は扱わない
  end
  local vars = {
    sourceDir = root,
    sourceParentDir = vim.fs.dirname(root),
    sourceDirName = vim.fs.basename(root),
    presetName = preset_name,
    dollar = "$",
  }
  local unknown = false
  local result = value:gsub("%${(.-)}", function(name)
    if vars[name] == nil then
      unknown = true
      return nil -- nil を返すと、置き換えずに元のまま残る
    end
    return vars[name]
  end)
  if unknown then
    return nil
  end
  -- 相対パスなら、プロジェクトのフォルダーからのパスとみなす
  return vim.fs.normalize(vim.fs.abspath(result, { cwd = root }))
end

-- decode() したファイルの中身のリストから、選べるビルドのプリセットの一覧を作る
-- 要素は { name = ビルドのプリセットの名前, configure = configure のプリセットの名前, label = 表示する名前,
--          binary_dir = ビルド用のフォルダー（わからなければ nil） }
-- root はプロジェクトのフォルダー（binaryDir のマクロの展開に使う）
---@param files table[]
---@param root string
---@return cxxkit.Preset[]
function M.build_presets(files, root)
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
        -- binaryDir は受け継がれる。${presetName} は、受け継いだ側のプリセットの名前になる
        local binary_dir = M.field(configure_by_name, configure, "binaryDir")
        if binary_dir then
          binary_dir = M.expand_binary_dir(binary_dir, root, configure_name)
        end
        table.insert(result, {
          name = name,
          configure = configure_name,
          -- displayName も受け継がれない。無ければ configure のプリセットの displayName、それも無ければ名前
          label = preset.displayName or configure.displayName or name,
          binary_dir = binary_dir,
        })
      end
    end
  end
  return result
end

-- root のフォルダーのプリセットのファイルを読み、ビルドのプリセットの一覧を返す
-- ファイルが無いか、読めないときは nil とエラーのメッセージを返す
---@param root string
---@return cxxkit.Preset[]? presets
---@return string? err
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
  return M.build_presets(files, root)
end

return M
```

### lua/cxxkit/build.lua

プリセットを選んで configure とビルドを行い、quickfix に入れる。（第33章、書き換え：第34章、第39章）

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

-- ビルドをして、結果を知らせる。成功すれば true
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
  return code == 0
end

-- root でタスクを始める。前のタスクが動いていれば、始めない
-- what はメッセージに使う作業の名前（「ビルド」「テスト」）。テストのモジュールからも使う
---@param root string
---@param fn async fun() タスクの中で動かす関数
---@param what? string
function M.start(root, fn, what)
  what = what or "ビルド"
  if vim.fn.executable("cmake") == 0 then
    require("cxxkit.log").error("cmake が見つかりません。Developer PowerShell から Neovim を起動してください（第23章）")
    return
  end
  if running[root] then
    require("cxxkit.log").warn("ビルドかテストの途中です。止めるときは :CxxBuildStop を実行してください")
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
        require("cxxkit.log").warn(what .. "を止めました")
      elseif err ~= nil then
        require("cxxkit.log").error(task:traceback(err))
      end
    end)
  end)
end

-- 今のバッファのプロジェクトのフォルダーを返す。見つからなければ知らせて nil
---@return string?
function M.current_root()
  local root = require("cxxkit.project").root(0)
  if not root then
    require("cxxkit.log").warn("CMakePresets.json のあるフォルダーが見つかりません")
    return nil
  end
  return vim.fs.normalize(root)
end

-- :CxxPreset。プリセットを選んで、configure をする
function M.select()
  local root = M.current_root()
  if not root then
    return
  end
  M.start(root, function()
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

-- 選んであるプリセットでビルドする。まだ選んでいなければ、選んで configure してから
-- タスクの中から呼ぶ。ビルドが成功すればプリセットを、そうでなければ nil を返す
---@async
---@param root string
---@return cxxkit.Preset?
function M.build_in_task(root)
  local state = require("cxxkit.project").state(root)
  local preset = state.preset or select_preset(root)
  if not preset then
    return nil
  end
  local qf_id = new_qflist("cxxkit: build " .. preset.name)
  if not state.preset then
    if not configure(root, preset, qf_id) then
      return nil
    end
    state.preset = preset
  end
  if not build(root, preset, qf_id) then
    return nil
  end
  return preset
end

-- :CxxBuild
function M.build()
  local root = M.current_root()
  if not root then
    return
  end
  vim.cmd.wall() -- 変更したファイルを保存してからビルドする
  M.start(root, function()
    M.build_in_task(root)
  end)
end

-- :CxxBuildStop。動いている configure、ビルド、テストを止める
function M.stop()
  local root = M.current_root()
  if not root then
    return
  end
  if not running[root] then
    require("cxxkit.log").info("動いているビルドやテストはありません")
    return
  end
  running[root]:close()
end

return M
```

### lua/cxxkit/test.lua

GoogleTest のテストを動かし、結果をソースの横と quickfix に出す。（第34章、書き換え：第35章、第39章）

```lua
-- GoogleTest のテストをビルドしてから動かし、結果をソースの横と quickfix リストに出す
local M = {}

--- GoogleTest の実行ファイル
---@class cxxkit.TestExe
---@field exe string 実行ファイルのパス
---@field cwd? string テストを動かすフォルダー

--- 1 つのテスト
---@class cxxkit.TestCase
---@field name string "スイート名.テスト名"
---@field file? string テストを書いたファイル
---@field line? integer テストを書いた行
---@field exe? string 実行ファイルのパス（list_tests() が足す）
---@field cwd? string テストを動かすフォルダー（list_tests() が足す）

---@alias cxxkit.TestStatus "passed"|"failed"|"skipped"

---@class cxxkit.TestFailure
---@field file? string
---@field line? integer
---@field message string

--- 1 つのテストの結果
---@class cxxkit.TestResult
---@field status cxxkit.TestStatus
---@field ms? integer かかった時間（ミリ秒）
---@field failures cxxkit.TestFailure[]

local async = vim.async
local ns = vim.api.nvim_create_namespace("cxxkit.test")
local group = vim.api.nvim_create_augroup("cxxkit.test", { clear = true })

-- 結果の色。利用者が先に決めた色があれば、そちらを使う
local function set_highlights()
  vim.api.nvim_set_hl(0, "CxxkitTestPassed", { link = "DiagnosticOk", default = true })
  vim.api.nvim_set_hl(0, "CxxkitTestFailed", { link = "DiagnosticError", default = true })
  vim.api.nvim_set_hl(0, "CxxkitTestSkipped", { link = "Comment", default = true })
end
set_highlights()
-- カラースキームを変えると色の設定が消えるので、そのたびに決め直す
vim.api.nvim_create_autocmd("ColorScheme", { group = group, callback = set_highlights })

local JSON_OPTS = { luanil = { object = true, array = true } }

---------------------------------------------------------------------------
-- 出力を読む関数。Neovim の画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- ctest --show-only=json-v1 の出力から、GoogleTest の実行ファイルを集める
-- 返すのは { exe = 実行ファイル, cwd = テストを動かすフォルダー } のリスト（同じ exe は 1 回だけ）
---@param text string
---@return cxxkit.TestExe[]? list
---@return string? err
function M.parse_ctest(text)
  local ok, data = pcall(vim.json.decode, text, JSON_OPTS)
  if not ok or type(data) ~= "table" then
    return nil, "ctest の出力を読めませんでした"
  end
  local list, seen = {}, {}
  for _, test in ipairs(data.tests or {}) do
    local command = test.command or {}
    -- gtest_discover_tests() で登録したテストには --gtest_filter= が付いている
    -- 付いていない実行ファイルは GoogleTest のものとは限らないので、動かさない
    local is_gtest = false
    for i = 2, #command do
      if vim.startswith(command[i], "--gtest_filter=") then
        is_gtest = true
      end
    end
    local exe = command[1]
    if is_gtest and not seen[exe] then
      seen[exe] = true
      local cwd
      for _, property in ipairs(test.properties or {}) do
        if property.name == "WORKING_DIRECTORY" then
          cwd = property.value
        end
      end
      table.insert(list, { exe = exe, cwd = cwd })
    end
  end
  return list
end

-- --gtest_list_tests で書かせた JSON から、テストの一覧を作る
-- 返すのは { name = "スイート名.テスト名", file = ..., line = ... } のリスト
---@param text string
---@return cxxkit.TestCase[]? tests
---@return string? err
function M.parse_list(text)
  local ok, data = pcall(vim.json.decode, text, JSON_OPTS)
  if not ok or type(data) ~= "table" then
    return nil, "テストの一覧を読めませんでした"
  end
  local tests = {}
  for _, suite in ipairs(data.testsuites or {}) do
    for _, test in ipairs(suite.testsuite or {}) do
      table.insert(tests, { name = suite.name .. "." .. test.name, file = test.file, line = test.line })
    end
  end
  return tests
end

-- テストを動かして書かせた JSON から、テストごとの結果を作る
-- 返すのは名前をキーにした表。値は次の形
--   { status = "passed" | "failed" | "skipped", ms = かかった時間,
--     failures = { { file = ..., line = ..., message = ... }, ... } }
---@param text string
---@return table<string, cxxkit.TestResult>? results
---@return string? err
function M.parse_report(text)
  local ok, data = pcall(vim.json.decode, text, JSON_OPTS)
  if not ok or type(data) ~= "table" then
    return nil, "テストの結果を読めませんでした"
  end
  local results = {}
  for _, suite in ipairs(data.testsuites or {}) do
    for _, case in ipairs(suite.testsuite or {}) do
      local failures = {}
      for _, failure in ipairs(case.failures or {}) do
        -- 1 行目が「ファイル:行」、2 行目からがメッセージ
        local file, line, message = failure.failure:match("^(.-):(%d+)\n(.*)$")
        if not file then
          -- 例外などで場所がわからないときは、テストの場所を使う
          file, line, message = case.file, case.line, failure.failure
        end
        table.insert(failures, { file = file, line = tonumber(line), message = message })
      end

      local status = "passed"
      if #failures > 0 then
        status = "failed"
      elseif case.result == "SKIPPED" or case.status == "NOTRUN" then
        status = "skipped"
      end

      -- time は "0.002s" のような文字列
      local seconds = tonumber((case.time or ""):match("^([%d.]+)s$"))
      results[suite.name .. "." .. case.name] = {
        status = status,
        ms = seconds and math.floor(seconds * 1000 + 0.5),
        failures = failures,
      }
    end
  end
  return results
end

-- tests の中から、ファイル file の line 行目またはその上にある、いちばん近いテストを探す
---@param tests cxxkit.TestCase[]
---@param file string
---@param line integer
---@return cxxkit.TestCase?
function M.nearest(tests, file, line)
  local path_key = require("cxxkit.project").path_key
  local key = path_key(file)
  local found
  for _, test in ipairs(tests) do
    if test.file and path_key(test.file) == key and test.line <= line then
      if not found or test.line > found.line then
        found = test
      end
    end
  end
  return found
end

---------------------------------------------------------------------------
-- コマンドを動かす関数。どれもタスクの中から呼ぶ
---------------------------------------------------------------------------

-- cmd に JSON を一時ファイルへ書く引数を足して動かし、その中身と vim.system() の結果を返す
local function run_json(cmd, cwd)
  local file = vim.fn.tempname() .. ".json"
  table.insert(cmd, "--gtest_output=json:" .. file)
  local result = async.await(3, vim.system, cmd, { cwd = cwd, text = true })
  async.await(vim.schedule)
  local text
  if vim.fn.filereadable(file) == 1 then
    text = table.concat(vim.fn.readfile(file), "\n")
    os.remove(file)
  end
  return text, result
end

-- ビルドのフォルダー bindir にある GoogleTest のテストを全部調べる
-- 返すのは { name, file, line, exe, cwd } のリスト
local function list_tests(bindir)
  local result = async.await(3, vim.system, { "ctest", "--test-dir", bindir, "--show-only=json-v1" }, { text = true })
  async.await(vim.schedule)
  if result.code ~= 0 then
    return nil, "ctest でテストを調べられませんでした。先に :CxxBuild でビルドできるか確かめてください"
  end
  local exes, err = M.parse_ctest(result.stdout)
  if not exes then
    return nil, err
  end

  local tests = {}
  for _, item in ipairs(exes) do
    local cwd = item.cwd or bindir
    local text = run_json({ item.exe, "--gtest_list_tests" }, cwd)
    for _, test in ipairs(text and M.parse_list(text) or {}) do
      -- ソースのパスが相対パスなら、テストを動かすフォルダーからのパス
      if test.file then
        test.file = vim.fs.abspath(test.file, { cwd = cwd })
      end
      test.exe, test.cwd = item.exe, cwd
      table.insert(tests, test)
    end
  end
  return tests
end

-- テストが途中で落ちて結果が残らなかったとき、出力を quickfix リストで見られるようにする
local function show_output(exe, result)
  local items = {}
  for _, line in ipairs(vim.split((result.stdout or "") .. (result.stderr or ""), "\n")) do
    table.insert(items, { text = (line:gsub("\r$", "")), valid = 0 })
  end
  vim.fn.setqflist({}, " ", { nr = "$", title = "cxxkit: test output " .. vim.fs.basename(exe), items = items })
  vim.cmd.copen()
end

---------------------------------------------------------------------------
-- 結果を表示する
---------------------------------------------------------------------------

-- バッファ buf に、そのファイルにあるテストの結果を行の右端に表示する
local function show_in_buffer(buf)
  vim.api.nvim_buf_clear_namespace(buf, ns, 0, -1)
  local root = require("cxxkit.project").root(buf)
  if not root then
    return
  end
  local state = require("cxxkit.project").state(vim.fs.normalize(root))
  if not state.tests or not state.test_results then
    return
  end
  local path_key = require("cxxkit.project").path_key
  local key = path_key(vim.api.nvim_buf_get_name(buf))
  local line_count = vim.api.nvim_buf_line_count(buf)
  for _, test in ipairs(state.tests) do
    local result = state.test_results[test.name]
    if result and test.file and path_key(test.file) == key and test.line <= line_count then
      local text, hl
      if result.status == "passed" then
        text, hl = ("✓ %d ms"):format(result.ms or 0), "CxxkitTestPassed"
      elseif result.status == "failed" then
        text, hl = "✗ 失敗", "CxxkitTestFailed"
      else
        text, hl = "- 飛ばした", "CxxkitTestSkipped"
      end
      vim.api.nvim_buf_set_extmark(buf, ns, test.line - 1, 0, {
        virt_text = { { text, hl } },
        virt_text_pos = "eol",
      })
    end
  end
end

-- 読み込んであるバッファすべてに、結果を表示し直す
local function show_all()
  for _, buf in ipairs(vim.api.nvim_list_bufs()) do
    if vim.api.nvim_buf_is_loaded(buf) and vim.api.nvim_buf_get_name(buf) ~= "" then
      show_in_buffer(buf)
    end
  end
end

-- あとから開いたファイルにも、結果を表示する
vim.api.nvim_create_autocmd("BufReadPost", {
  group = group,
  callback = function(args)
    show_in_buffer(args.buf)
  end,
})

-- tests を動かして、結果を覚えて表示する。target を渡せば、そのテストだけを動かす
local function run_tests(root, tests, target)
  local log = require("cxxkit.log")
  local state = require("cxxkit.project").state(root)
  state.tests = tests
  state.test_results = state.test_results or {}

  -- 動かす実行ファイルを、重ならないように集める
  local exes, seen = {}, {}
  for _, test in ipairs(target and { target } or tests) do
    if not seen[test.exe] then
      seen[test.exe] = true
      table.insert(exes, test)
    end
  end

  local counts = { passed = 0, failed = 0, skipped = 0 }
  local items = {}
  for _, item in ipairs(exes) do
    local cmd = { item.exe }
    if target then
      table.insert(cmd, "--gtest_filter=" .. target.name)
    end
    local text, result = run_json(cmd, item.cwd)
    local report = text and M.parse_report(text)
    if not report then
      log.error(("テストの結果を読めませんでした（%s）。途中で落ちたのかもしれません"):format(vim.fs.basename(item.exe)))
      show_output(item.exe, result)
      return
    end
    -- 一覧の順に見ていくと、quickfix リストの並びがソースの順になる
    for _, test in ipairs(tests) do
      local r = test.exe == item.exe and report[test.name]
      if r then
        state.test_results[test.name] = r
        counts[r.status] = counts[r.status] + 1
        for _, failure in ipairs(r.failures) do
          table.insert(items, {
            filename = failure.file,
            lnum = failure.line,
            text = test.name .. ": " .. failure.message,
            type = "E",
          })
        end
      end
    end
  end

  vim.fn.setqflist({}, " ", { nr = "$", title = "cxxkit: test", items = items })
  vim.cmd.cwindow() -- 失敗があれば開き、無ければ閉じる
  show_all()

  local msg = ("テスト：成功 %d、失敗 %d、飛ばした %d"):format(counts.passed, counts.failed, counts.skipped)
  if counts.failed > 0 then
    log.error(msg)
  else
    log.info(msg)
  end
end

-- ビルドしてから、テストの一覧を作って返す。うまくいかなければ知らせて nil。タスクの中から呼ぶ
local function build_and_list(root)
  local preset = require("cxxkit.build").build_in_task(root)
  if not preset then
    return nil
  end
  if not preset.binary_dir then
    require("cxxkit.log").error(
      ("ビルドのフォルダーがわかりません。%s の binaryDir を確かめてください"):format(preset.configure)
    )
    return nil
  end
  local tests, err = list_tests(preset.binary_dir)
  if not tests then
    require("cxxkit.log").error(err)
    return nil
  end
  if #tests == 0 then
    require("cxxkit.log").warn("テストが見つかりません。CMakeLists.txt で gtest_discover_tests() を使っているか確かめてください")
    return nil
  end
  return tests
end

-- :CxxTest。ビルドしてから、テストを全部動かす
function M.run_all()
  local build = require("cxxkit.build")
  local root = build.current_root()
  if not root then
    return
  end
  if vim.fn.executable("ctest") == 0 then
    require("cxxkit.log").error("ctest が見つかりません。Developer PowerShell から Neovim を起動してください（第23章）")
    return
  end
  vim.cmd.wall()
  build.start(root, function()
    local tests = build_and_list(root)
    if tests then
      run_tests(root, tests, nil)
    end
  end, "テスト")
end

-- :CxxTestNearest。ビルドしてから、カーソルのあるテストだけを動かす
function M.run_nearest()
  local build = require("cxxkit.build")
  local root = build.current_root()
  if not root then
    return
  end
  if vim.fn.executable("ctest") == 0 then
    require("cxxkit.log").error("ctest が見つかりません。Developer PowerShell から Neovim を起動してください（第23章）")
    return
  end
  -- ビルドの間にカーソルやバッファが変わるかもしれないので、今のうちに覚えておく
  local file = vim.api.nvim_buf_get_name(0)
  local line = vim.api.nvim_win_get_cursor(0)[1]
  vim.cmd.wall()
  build.start(root, function()
    local tests = build_and_list(root)
    if not tests then
      return
    end
    local target = M.nearest(tests, file, line)
    if not target then
      require("cxxkit.log").warn("カーソルの位置か、その上にテストが見つかりません")
      return
    end
    run_tests(root, tests, target)
  end, "テスト")
end

return M
```

## F.8 診断・LSP・Tree-sitter

### lua/cxxkit/tidy.lua

clang-tidy の結果を診断として出す。（第35章、書き換え：第39章）

```lua
-- clang-tidy でファイルを調べ、結果を診断（vim.diagnostic）としてソースに出す
local M = {}

--- clang-tidy の出力の 1 つの診断
---@class cxxkit.TidyDiagnostic
---@field file string ファイルのパス（clang-tidy が書いたまま）
---@field lnum integer 行（1 から数える）
---@field col integer 桁（1 から数える）
---@field severity vim.diagnostic.Severity
---@field message string
---@field code? string チェックの名前（note には無い）

-- 診断の名前空間。利用者は同じ名前で nvim_create_namespace() を呼べば、この番号を得られる
local ns = vim.api.nvim_create_namespace("cxxkit.tidy")

-- バッファごとに、動いている clang-tidy を覚えておく
local running = {}

-- clang-tidy の重要度の言葉を、vim.diagnostic の重要度に直す表
local severities = {
  ["fatal error"] = vim.diagnostic.severity.ERROR,
  error = vim.diagnostic.severity.ERROR,
  warning = vim.diagnostic.severity.WARN,
  note = vim.diagnostic.severity.HINT,
}

local JSON_OPTS = { luanil = { object = true, array = true } }

---------------------------------------------------------------------------
-- 出力を読む関数。Neovim の画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- clang-tidy の出力から、診断のリストを作る
-- 返すのは { file, lnum, col, severity, message, code } のリスト。lnum と col は 1 から数える
---@param text string
---@return cxxkit.TidyDiagnostic[]
function M.parse(text)
  local diagnostics = {}
  for line in vim.gsplit(text, "\n", { plain = true }) do
    line = line:gsub("\r$", "")
    -- C:\...\a.cpp:12:5: warning: use nullptr [modernize-use-nullptr]
    local file, lnum, col, kind, message = line:match("^(.-):(%d+):(%d+): ([%a ]-): (.*)$")
    if file and severities[kind] then
      -- 最後の [ ] の中が、チェックの名前（note には無い）
      local body, code = message:match("^(.-) %[([%w%-%.,]+)%]$")
      table.insert(diagnostics, {
        file = file,
        lnum = tonumber(lnum),
        col = tonumber(col),
        severity = severities[kind],
        message = body or message,
        code = code,
      })
    end
  end
  return diagnostics
end

-- compile_commands.json の中身 text に、ファイル file の項目があるかを調べる
---@param text string
---@param file string
---@return boolean
function M.has_entry(text, file)
  local ok, entries = pcall(vim.json.decode, text, JSON_OPTS)
  if not ok or type(entries) ~= "table" then
    return false
  end
  local path_key = require("cxxkit.project").path_key
  local key = path_key(file)
  for _, entry in ipairs(entries) do
    -- file は、directory からの相対パスのこともある
    if entry.file and path_key(vim.fs.abspath(entry.file, { cwd = entry.directory })) == key then
      return true
    end
  end
  return false
end

---------------------------------------------------------------------------
-- clang-tidy を動かして、結果を出す
---------------------------------------------------------------------------

-- compile_commands.json のあるフォルダーを探す。見つかれば、フォルダーとファイルのパスを返す
-- 選んであるプリセットがあれば、そのビルドのフォルダーだけを見る
-- まだ選んでいなければ、ビルドのプリセットを前から順に見る
local function find_database(root)
  local state = require("cxxkit.project").state(root)
  local dirs = {}
  if state.preset then
    table.insert(dirs, state.preset.binary_dir)
  else
    for _, preset in ipairs(require("cxxkit.presets").load(root) or {}) do
      table.insert(dirs, preset.binary_dir)
    end
  end
  for _, dir in ipairs(dirs) do
    local path = vim.fs.joinpath(dir, "compile_commands.json")
    if vim.uv.fs_stat(path) then
      return dir, path
    end
  end
  return nil
end

-- バッファ buf のファイルを clang-tidy で調べ、結果を診断として出す
-- quiet が true なら（保存のたびに動かすとき）、知らせるだけのメッセージを出さない
---@param buf integer
---@param quiet? boolean
function M.run(buf, quiet)
  if buf == 0 then
    buf = vim.api.nvim_get_current_buf()
  end
  local log = require("cxxkit.log")
  local function notice(msg)
    if not quiet then
      log.warn(msg)
    end
  end

  if vim.fn.executable("clang-tidy") == 0 then
    notice("clang-tidy が見つかりません")
    return
  end
  local file = vim.api.nvim_buf_get_name(buf)
  local project = require("cxxkit.project")
  local root = file ~= "" and project.root(buf)
  if not root then
    notice("CMakePresets.json のあるフォルダーが見つかりません")
    return
  end
  root = vim.fs.normalize(root)
  local dir, database = find_database(root)
  if not dir then
    notice("compile_commands.json が見つかりません。先に :CxxPreset で configure してください")
    return
  end
  if not M.has_entry(table.concat(vim.fn.readfile(database), "\n"), file) then
    notice(("%s は compile_commands.json に載っていません。ヘッダーは、読み込んでいる .cpp を調べてください"):format(
      vim.fs.basename(file)
    ))
    return
  end

  -- clang-tidy はディスクのファイルを読むので、変更があれば保存する
  if vim.bo[buf].modified then
    vim.api.nvim_buf_call(buf, function()
      vim.cmd.update()
    end)
  end

  -- 前の clang-tidy がまだ動いていれば止める
  if running[buf] then
    running[buf]:close()
    running[buf] = nil
  end

  -- 保存すると changedtick が増えるので、保存したあとで覚える
  local tick = vim.api.nvim_buf_get_changedtick(buf)
  local options = require("cxxkit.config").options.tidy
  local cmd = { "clang-tidy", "-p", dir, "--quiet" }
  vim.list_extend(cmd, options.args)
  table.insert(cmd, file)

  local obj
  obj = vim.system(cmd, { cwd = root, text = true, timeout = options.timeout }, function(result)
    -- ここは Neovim の API を呼べない場所なので、あとで実行する
    vim.schedule(function()
      if running[buf] ~= obj then
        return -- 新しい clang-tidy に置き換えられた
      end
      running[buf] = nil
      if not vim.api.nvim_buf_is_valid(buf) then
        return -- その間にバッファが消された
      end
      if result.code == 124 then
        log.error("clang-tidy に時間がかかりすぎたので止めました")
        return
      end
      if vim.api.nvim_buf_get_changedtick(buf) ~= tick then
        -- 行がずれているかもしれないので、出さない
        notice("調べている間にバッファが変わったので、結果を捨てました")
        return
      end

      -- 今のファイルの診断だけを取り出し、0 から数える位置に直す
      local key = project.path_key(file)
      local diagnostics = {}
      for _, d in ipairs(M.parse(result.stdout)) do
        if project.path_key(vim.fs.abspath(d.file, { cwd = dir })) == key then
          table.insert(diagnostics, {
            lnum = d.lnum - 1,
            col = d.col - 1,
            severity = d.severity,
            message = d.message,
            code = d.code,
            source = "clang-tidy",
          })
        end
      end
      vim.diagnostic.set(ns, buf, diagnostics)

      if result.code ~= 0 and #diagnostics == 0 then
        log.error("clang-tidy が失敗しました\n" .. result.stderr)
      elseif not quiet then
        log.info(("clang-tidy の結果：%d 件"):format(#diagnostics))
      end
    end)
  end)
  running[buf] = obj
end

-- バッファ buf の clang-tidy の診断を消す。動いていれば止める
---@param buf integer
function M.clear(buf)
  if buf == 0 then
    buf = vim.api.nvim_get_current_buf()
  end
  if running[buf] then
    running[buf]:close()
    running[buf] = nil
  end
  vim.diagnostic.reset(ns, buf)
end

-- バッファ buf の clang-tidy の診断の数を返す（:CxxkitInfo で使う）
---@param buf integer
---@return integer
function M.count(buf)
  return #vim.diagnostic.get(buf, { namespace = ns })
end

return M
```

### lua/cxxkit/lsp.lua

clangd 独自の問い合わせ。（第36章、書き換え：第39章）

```lua
-- clangd に、LSP の決まりには無い、clangd 独自の問い合わせをする
local M = {}

---------------------------------------------------------------------------
-- 結果を読む関数。Neovim の画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- clangd が返した AST のノードを、表示する行のリストにする
-- 返すのは、行のリストと、行ごとのノードの範囲（LSP の Range。無いノードは false）のリスト
---@param root table clangd が返した AST のノード
---@return string[] lines
---@return (lsp.Range|false)[] ranges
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
---@param buf integer
---@return vim.lsp.Client?
function M.clangd(buf)
  return vim.lsp.get_clients({ bufnr = buf, name = "clangd" })[1]
end

-- バッファ buf と対になるファイルを clangd に尋ね、終わったら on_done(パス) を呼ぶ
-- clangd が答えられなかったときは on_done(nil) を呼ぶ
-- clangd がつながっていなくて、尋ねられなかったときは false を返す（on_done は呼ばない）
---@param buf integer
---@param on_done fun(path: string?)
---@return boolean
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
---@param buf integer
---@param line1? integer
---@param line2? integer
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

### lua/cxxkit/define.lua

宣言から定義の雛形を作る（Tree-sitter）。（第37章、書き換え：第39章）

```lua
-- ヘッダーの関数の宣言から、ソースに定義の雛形を作る
local M = {}

--- 定義の雛形を作るのに要るもの
---@class cxxkit.Signature
---@field namespaces string[] 外側から順の名前空間の名前
---@field classes string[] 外側から順のクラスの名前
---@field ret string 戻り値の型（コンストラクターでは ""）
---@field name string 関数の名前
---@field params string 引数（既定の値を除いたもの）
---@field postfix string 引数のうしろに書くもの（const など）

-- ヘッダーのファイルタイプが c でも、C++ のパーサーで読む
local LANG = "cpp"

-- queries/cpp/cxxkit_define.scm を読み込んで覚えておく。読み込めなければ false
local query
local function get_query()
  if query == nil then
    local ok, q = pcall(vim.treesitter.query.get, LANG, "cxxkit_define")
    query = ok and q or false
  end
  return query or nil
end

-- ノードの文字列。改行や続いた空白は、空白 1 つにまとめる
-- source はバッファ番号か文字列（第38章のテストでは文字列を使う）
---@param node TSNode
---@param source integer|string バッファの番号か、コードの文字列
---@return string
local function text(node, source)
  return (vim.treesitter.get_node_text(node, source):gsub("%s+", " "))
end

-- from から to までの文字列。from と to は { 行, 桁, バイト }（node:start() の戻り値）
local function slice(source, from, to)
  local result
  if type(source) == "string" then
    result = source:sub(from[3] + 1, to[3])
  else
    result = table.concat(vim.api.nvim_buf_get_text(source, from[1], from[2], to[1], to[2], {}), "\n")
  end
  return vim.trim((result:gsub("%s+", " ")))
end

-- 1 つのマッチの、キャプチャーの名前からノードへの表を作る
local function captures_of(match)
  local nodes = {}
  for id, list in pairs(match) do
    nodes[get_query().captures[id]] = list[1]
  end
  return nodes
end

-- 戻り値の型に含めない、宣言の前に付く語の種類
local SKIP_SPECIFIERS = {
  storage_class_specifier = true, -- static、inline など
  explicit_function_specifier = true, -- explicit
  attribute_specifier = true,
  attribute_declaration = true, -- [[nodiscard]] など
  ms_declspec_modifier = true,
  comment = true,
}

-- 引数のリストのあとに付く語のうち、定義にも書くもの
local KEEP_POSTFIX = {
  type_qualifier = true, -- const
  ref_qualifier = true, -- & と &&
  noexcept = true,
  throw_specifier = true,
  trailing_return_type = true, -- -> int
  requires_clause = true,
}

---------------------------------------------------------------------------
-- 宣言を読む関数。画面には触らないので、第38章でテストを書ける
---------------------------------------------------------------------------

-- 関数の宣言を読み、定義に要るものを返す。作れないときは nil と理由を返す
-- declaration は宣言全体、func はその中の function_declarator のノード
---@param declaration TSNode
---@param func TSNode
---@param source integer|string バッファの番号か、コードの文字列
---@return cxxkit.Signature? sig
---@return string? reason 作れないときの理由
function M.signature(declaration, func, source)
  -- = 0 の付いた純粋仮想関数には、ふつう定義を書かない
  if declaration:field("default_value")[1] then
    return nil, "純粋仮想関数には、定義の雛形を作りません"
  end

  -- 名前空間とクラスの名前を、外側から順に集める
  local namespaces, classes = {}, {}
  local parent = declaration:parent()
  while parent do
    local kind = parent:type()
    if kind == "template_declaration" then
      return nil, "テンプレートには対応していません"
    elseif kind == "friend_declaration" then
      return nil, "friend の宣言には対応していません"
    elseif kind == "class_specifier" or kind == "struct_specifier" or kind == "union_specifier" then
      local name = parent:field("name")[1]
      if not name then
        return nil, "名前の無いクラスの中の宣言です"
      end
      table.insert(classes, 1, text(name, source))
    elseif kind == "namespace_definition" then
      local name = parent:field("name")[1]
      if not name then
        return nil, "名前の無い名前空間の中の宣言です"
      end
      table.insert(namespaces, 1, text(name, source))
    end
    parent = parent:parent()
  end

  -- 戻り値の型：宣言子より前の、名前のある子のうち、static などを除いたもの
  local outer = declaration:field("declarator")[1]
  local ret = {}
  for child in declaration:iter_children() do
    if child:equal(outer) then
      break
    end
    if child:named() and not SKIP_SPECIFIERS[child:type()] then
      table.insert(ret, text(child, source))
    end
  end
  local ret_text = table.concat(ret, " ")
  -- 参照やポインターを返す関数では、& や * が宣言子の側にある
  if not outer:equal(func) then
    ret_text = ret_text .. slice(source, { outer:start() }, { func:start() })
  end

  -- 引数：既定の値（= 以降）を取り除く
  local params = {}
  local postfix = {}
  local after_params = false
  for child in func:iter_children() do
    local kind = child:type()
    if kind == "parameter_list" then
      after_params = true
      for param in child:iter_children() do
        local pkind = param:type()
        if pkind == "optional_parameter_declaration" then
          local value = param:field("default_value")[1]
          local before = slice(source, { param:start() }, { value:start() })
          table.insert(params, vim.trim((before:gsub("=$", ""))))
        elseif pkind ~= "(" and pkind ~= ")" and pkind ~= "," and pkind ~= "comment" then
          table.insert(params, text(param, source))
        end
      end
    elseif after_params and KEEP_POSTFIX[kind] then
      -- override、final、属性は、定義には書かない
      table.insert(postfix, text(child, source))
    end
  end

  return {
    namespaces = namespaces,
    classes = classes,
    ret = ret_text,
    name = text(func:field("declarator")[1], source),
    params = table.concat(params, ", "),
    postfix = table.concat(postfix, " "),
  }
end

-- 定義の 1 行目を作る。with_namespaces が true なら、名前空間の名前も付ける
---@param sig cxxkit.Signature
---@param with_namespaces boolean
---@return string
function M.head(sig, with_namespaces)
  local scope = {}
  if with_namespaces then
    vim.list_extend(scope, sig.namespaces)
  end
  vim.list_extend(scope, sig.classes)
  table.insert(scope, sig.name)
  local head = table.concat(scope, "::") .. "(" .. sig.params .. ")"
  if sig.postfix ~= "" then
    head = head .. " " .. sig.postfix
  end
  if sig.ret ~= "" then
    head = sig.ret .. " " .. head
  end
  return head
end

-- 定義がすでにあるかを比べるための文字列（空白を除いた、戻り値の型より後ろ）
local function key(sig, with_namespaces)
  local head = M.head(vim.tbl_extend("force", sig, { ret = "" }), with_namespaces)
  return (head:gsub("%s", ""))
end

-- ノードが属している名前空間の名前を、外側から "::" でつないで返す
local function namespace_path(node, source)
  local names = {}
  while node do
    if node:type() == "namespace_definition" then
      local name = node:field("name")[1]
      -- 名前の無い名前空間は、宣言の側で断っているので、どの名前とも合わない印にする
      table.insert(names, 1, name and text(name, source) or "")
    end
    node = node:parent()
  end
  return table.concat(names, "::")
end

---------------------------------------------------------------------------
-- バッファを読み書きする
---------------------------------------------------------------------------

-- バッファ buf の構文木の根を返す。C++ のパーサーが無ければ nil
local function root_of(buf)
  local parser = vim.treesitter.get_parser(buf, LANG)
  if not parser then
    return nil
  end
  return parser:parse()[1]:root()
end

-- カーソルの位置にある関数の宣言を探す。見つかれば宣言と関数の宣言子のノードを返す
local function declaration_at_cursor(buf, root)
  local row, col = unpack(vim.api.nvim_win_get_cursor(0))
  row = row - 1
  local best
  for _, match in get_query():iter_matches(root, buf) do
    local nodes = captures_of(match)
    if nodes.declaration and vim.treesitter.is_in_node_range(nodes.declaration, row, col) then
      -- 入れ子になっていれば、いちばん内側（短いもの）を選ぶ
      if not best or nodes.declaration:byte_length() < best.declaration:byte_length() then
        best = nodes
      end
    end
  end
  if best then
    return best.declaration, best["function"]
  end
  return nil
end

-- ソースのバッファ buf に、sig の定義の雛形を入れ、カーソルを移す
local function insert_definition(buf, sig)
  local log = require("cxxkit.log")
  local root = root_of(buf)
  if not root then
    return
  end

  -- 名前空間と、すでにある定義を集める
  local wanted = table.concat(sig.namespaces, "::")
  local target -- 雛形を入れる名前空間の { body } のノード
  local keys = { [key(sig, true)] = true, [key(sig, false)] = true }
  for _, match in get_query():iter_matches(root, buf) do
    local nodes = captures_of(match)
    if nodes.definition and keys[(text(nodes.definition, buf):gsub("%s", ""))] then
      vim.api.nvim_win_set_cursor(0, { nodes.definition:start() + 1, 0 })
      log.warn("定義はもうあります")
      return
    end
    if nodes.body and wanted ~= "" and namespace_path(nodes.namespace, buf) == wanted then
      target = nodes.body -- 同じ名前空間がいくつかあれば、最後のものを使う
    end
  end

  -- 入れる行：名前空間の閉じる } の行の前。その } が行頭に無ければ、ファイルの最後
  local row, lines
  if target then
    local end_row, end_col = target:end_()
    local closing = vim.api.nvim_buf_get_lines(buf, end_row, end_row + 1, false)[1]
    if closing:sub(1, end_col - 1):match("^%s*$") then
      row = end_row
      lines = { M.head(sig, false), "{", "}" }
    else
      target = nil -- namespace a { void f(); } のように 1 行で閉じていれば、使わない
    end
  end
  if not row then
    row = vim.api.nvim_buf_line_count(buf)
    lines = { M.head(sig, true), "{", "}" }
  end

  -- 前の行が空行でなければ、空行をはさむ。名前空間の中なら、閉じる } の前にも空行を残す
  local above = row > 0 and vim.api.nvim_buf_get_lines(buf, row - 1, row, false)[1] or ""
  local first = row
  if above:match("^%s*$") then
    if target then
      table.insert(lines, "")
    end
  else
    table.insert(lines, 1, "")
    first = row + 1
  end

  vim.api.nvim_buf_set_lines(buf, row, row, false, lines)
  -- { の行にカーソルを置く
  vim.api.nvim_win_set_cursor(0, { first + 2, 0 })
  log.info("定義の雛形を作りました。o で本体を書けます")
end

-- カーソルの位置の関数の宣言から、対になるソースに定義の雛形を作る
function M.define()
  local log = require("cxxkit.log")
  local buf = vim.api.nvim_get_current_buf()
  local path = vim.api.nvim_buf_get_name(buf)
  if path == "" then
    log.warn("このバッファにはファイル名がありません")
    return
  end
  local root = root_of(buf)
  if not root or not get_query() then
    log.warn("C++ の Tree-sitter パーサーか、クエリ cxxkit_define がありません（:checkhealth cxxkit）")
    return
  end

  local declaration, func = declaration_at_cursor(buf, root)
  if not declaration then
    log.warn("カーソルの位置に、関数の宣言がありません")
    return
  end
  local sig, reason = M.signature(declaration, func, buf)
  if not sig then
    log.warn(reason)
    return
  end

  local switch = require("cxxkit.switch")
  local function go(source_path)
    switch.open(source_path)
    insert_definition(vim.api.nvim_get_current_buf(), sig)
  end

  -- 対になるソースを探す（ヘッダーで実行したときは、ソースが見つかる）
  local found = vim.tbl_filter(function(p)
    return not require("cxxkit.header").is_header(p)
  end, switch.find_counterparts(path))
  if #found == 0 then
    log.warn("対になるソースが見つかりません。:CxxSwitch で作ってから、もう一度実行してください")
  elseif #found == 1 then
    go(found[1])
  else
    vim.ui.select(found, { prompt = "定義を作るソースを選んでください", kind = "cxxkit.define" }, function(choice)
      if choice then
        go(choice)
      end
    end)
  end
end

return M
```

### queries/cpp/cxxkit_define.scm

`:CxxDefine` が使う Tree-sitter のクエリ。（第37章）

```query
; cxxkit.nvim の :CxxDefine（第37章）が使うクエリ

; ヘッダーの関数の宣言（クラスの中のメンバー関数）
;   void add(std::string_view text);
;   const std::string& name() const;
((field_declaration
  declarator: [
    (function_declarator) @function
    (reference_declarator (function_declarator) @function)
    (pointer_declarator declarator: (function_declarator) @function)
  ]) @declaration
  ; 関数の本体の中にある宣言は除く
  (#not-has-ancestor? @declaration compound_statement))

; ヘッダーの関数の宣言（クラスの外の関数と、コンストラクター、デストラクター）
;   std::string_view trim(std::string_view text);
;   word_counter();
((declaration
  declarator: [
    (function_declarator) @function
    (reference_declarator (function_declarator) @function)
    (pointer_declarator declarator: (function_declarator) @function)
  ]) @declaration
  (#not-has-ancestor? @declaration compound_statement))

; ソースの名前空間
;   namespace textkit { ... }
(namespace_definition
  body: (declaration_list) @body) @namespace

; ソースの関数の定義（@definition は、名前と引数の部分）
;   void word_counter::add(std::string_view text) { ... }
(function_definition
  declarator: [
    (function_declarator) @definition
    (reference_declarator (function_declarator) @definition)
    (pointer_declarator declarator: (function_declarator) @definition)
  ])
```

## F.9 ヘルスチェックとヘルプ

### lua/cxxkit/health.lua

`:checkhealth cxxkit`。（第31章、書き換え：第33章、第34章、第35章、第36章、第37章）

```lua
-- :checkhealth cxxkit で実行される確認
local M = {}

local health = vim.health

-- Neovim の版を確かめる
local function check_nvim()
  if vim.fn.has("nvim-0.13") == 1 then
    health.ok("Neovim 0.13 以上です")
  else
    health.error("Neovim 0.13 以上が必要です", "Neovim を新しくしてください（第2章）")
  end
end

-- 設定を確かめる
local function check_config()
  local config = require("cxxkit.config")

  -- 型と値。setup() でも確かめているが、ここでも理由を表示する
  local ok, err = pcall(config.validate, config.options)
  if ok then
    health.ok("設定の型と値は正しいです")
  else
    health.error("設定に誤りがあります: " .. err)
  end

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
end

-- 外部のコマンドとパーサーを確かめる
local function check_tools()
  if vim.fn.executable("clang-format") == 1 then
    local result = vim.system({ "clang-format", "--version" }, { text = true }):wait()
    health.ok("clang-format: " .. vim.trim(result.stdout or ""))
  else
    health.warn(
      "clang-format が見つかりません。:CxxFormat は使えません",
      "第20章の手順で LLVM を入れ、その bin フォルダーを PATH に加えてください"
    )
  end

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

  if vim.fn.executable("clang-tidy") == 1 then
    local result = vim.system({ "clang-tidy", "--version" }, { text = true }):wait()
    -- 「LLVM version 20.1.8」のような、version を含む行だけを表示する
    local version = vim.iter(vim.split(result.stdout or "", "\n")):find(function(line)
      return line:find("version") ~= nil
    end)
    health.ok("clang-tidy: " .. vim.trim(version or ""))
  else
    health.warn(
      "clang-tidy が見つかりません。:CxxTidy は使えません",
      "第20章の手順で LLVM を入れ、その bin フォルダーを PATH に加えてください"
    )
  end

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

  -- ctest は cmake と同じフォルダーにあるので、cmake が見つかれば、ふつうは見つかる
  if vim.fn.executable("ctest") == 1 then
    health.ok("ctest があります")
  else
    health.warn(
      "ctest が見つかりません。:CxxTest と :CxxTestNearest は使えません",
      "Developer PowerShell から Neovim を起動してください（第23章）"
    )
  end

  if vim.treesitter.language.add("cpp") then
    health.ok("C++ の Tree-sitter パーサーがあります")
    -- パーサーの版が変わってノードの名前が変わると、クエリが読み込めなくなる
    local ok, err = pcall(vim.treesitter.query.get, "cpp", "cxxkit_define")
    if ok and err then
      health.ok("クエリ cxxkit_define を読み込めます")
    else
      health.error(
        "クエリ cxxkit_define を読み込めません。:CxxDefine は使えません: " .. tostring(err),
        "パーサーを入れ直すか、queries/cpp/cxxkit_define.scm を直してください（第37章）"
      )
    end
  else
    health.warn(
      "C++ の Tree-sitter パーサーがありません。:CxxFuncLines と :CxxDefine は使えません",
      "第19章の手順で、cpp のパーサーを入れてください"
    )
  end
end

function M.check()
  health.start("cxxkit.nvim")
  check_nvim()
  check_config()
  check_tools()
end

return M
```

### doc/cxxkit.txt

`:help cxxkit` のヘルプ。（第31章、書き換え：第32章、第33章、第34章、第35章、第36章、第37章、第39章）

```vimdoc
*cxxkit.txt*	C++ の開発を助ける小さな道具

==============================================================================
目次							*cxxkit-contents*

1. はじめに					|cxxkit-intro|
2. 設定						|cxxkit-config|
3. コマンド					|cxxkit-commands|
4. キーマップ					|cxxkit-mappings|
5. ハイライト					|cxxkit-highlights|
6. Lua の関数					|cxxkit-lua|

==============================================================================
1. はじめに					*cxxkit-intro* *cxxkit*

cxxkit.nvim は、C++ のコードを書くときの小さな作業を助けるプラグインです。
ヘッダーとソースの切り替え、`#pragma once` の挿入、関数の行数の表示、
clang-format による整形、CMake のプリセットを使ったビルド、GoogleTest の
テストの実行、clang-tidy の結果の表示、clangd の AST の表示、関数の定義の
雛形づくりができます。

Neovim 0.13 以上が必要です。動く環境かどうかは、次で確かめられます。 >vim
    :checkhealth cxxkit
<

==============================================================================
2. 設定							*cxxkit-config*

                                                              *cxxkit.setup()*
setup({opts})
    設定を変えます。呼ばなくても、既定の設定で動きます。 >lua
        require("cxxkit").setup({
          skip_dirs = { "build", "out", "third_party" },
        })
<
    {opts} に書かなかった項目は、既定の値のままです。リストの項目は、
    既定のリストに足されるのではなく、丸ごと置き換わります。

    {opts} の型は `cxxkit.Options` です。lua-language-server を使って
    いれば、設定の上に `---@type cxxkit.Options` と書くと、項目の名前が
    補完され、型の違う値に警告が出ます。 >lua
        ---@type cxxkit.Options
        local opts = { tidy = { on_save = true } }
        require("cxxkit").setup(opts)
<

					*cxxkit-config-header_extensions*
header_extensions	(`string[]`, 既定: `{ "h", "hpp", "hxx", "hh" }`)
    ヘッダーとみなす拡張子。

					*cxxkit-config-source_extensions*
source_extensions	(`string[]`, 既定: `{ "cpp", "cxx", "cc", "c" }`)
    ソースとみなす拡張子。

						*cxxkit-config-skip_dirs*
skip_dirs		(`string[]`, 既定: `{ "build", "out" }`)
    |:CxxSwitch| が対になるファイルを探すとき、中に入らないフォルダーの
    名前。「.」で始まるフォルダーには、この設定に関係なく入りません。

					*cxxkit-config-switch_with_clangd*
switch_with_clangd	(`boolean`, 既定: `true`)
    clangd がつながっていれば、|:CxxSwitch| は対になるファイルを、まず
    clangd に尋ねます。`false` にすると、ファイル名だけで探します。

					*cxxkit-config-long_function_lines*
long_function_lines	(`integer`, 既定: `40`)
    |:CxxFuncLines| で、これより行数の多い関数を目立つ色で表示します。

						*cxxkit-config-build*
build			(`table`)
    |:CxxPreset| と |:CxxBuild| の設定。次の項目があります。 >lua
        require("cxxkit").setup({
          build = { env = { VSLANG = "1033" } },
        })
<
    errorformat (`string[]`)
	出力からエラーの場所を読み取る書式。1 つの要素が 'errorformat' の
	1 つの書式です。既定では、MSVC と clang-cl のエラーと警告を読み
	取ります。
    encoding (`string`, 既定: `"char"`)
	出力の文字コード。`"char"` は Windows の既定の文字コードです。
	`""` にすると変換しません。
    env (`table`, 既定: `{}`)
	cmake に加える環境変数。`{ VSLANG = "1033" }` とすると、MSVC の
	メッセージが英語になります。

						*cxxkit-config-tidy*
tidy			(`table`)
    |:CxxTidy| の設定。次の項目があります。 >lua
        require("cxxkit").setup({
          tidy = { on_save = true },
        })
<
    args (`string[]`, 既定: `{}`)
	clang-tidy に加える引数。たとえば `{ "--checks=-*,modernize-*" }`。
	ふつうは、プロジェクトの `.clang-tidy` に書くほうがよいでしょう。
    on_save (`boolean`, 既定: `false`)
	`true` にすると、C と C++ のファイルを保存するたびに調べます。
    timeout (`integer`, 既定: `60000`)
	これより長く（ミリ秒）かかったら、clang-tidy を止めます。

==============================================================================
3. コマンド						*cxxkit-commands*

|:CxxkitInfo|、|:CxxPreset|、|:CxxBuild|、|:CxxBuildStop|、|:CxxTest| は
どこでも使えます。ほかのコマンドは、C と C++ のバッファでだけ使えます。

:CxxkitInfo						*:CxxkitInfo*
    今の設定と、今のファイルについてわかることを表示します。

:CxxSwitch						*:CxxSwitch*
    ヘッダーとソースを切り替えます。clangd がつながっていれば、まず
    clangd に尋ねます（|cxxkit-config-switch_with_clangd|）。clangd が
    答えられなければ、ファイル名で探します。同じフォルダーに無ければ、
    プロジェクトの中を探します。候補が複数あれば選べます。見つからな
    ければ、作るかを聞きます。

:CxxPragmaOnce					*:CxxPragmaOnce*
    ヘッダーの先頭に `#pragma once` を入れます。

:CxxFuncLines [{action}]				*:CxxFuncLines*
    関数ごとの行数を、関数の 1 行目の行末に表示します。{action} は
    `on`（表示する）、`off`（消す）、`toggle`（切り替える）のどれかで、
    省くと `toggle` です。C++ の Tree-sitter パーサーが必要です。

:CxxFormat						*:CxxFormat*
    clang-format でバッファを整形します。整形は裏で行うので、その間も
    編集を続けられます。整形の間にバッファを変えると、整形の結果は
    捨てます。

:CxxPreset						*:CxxPreset*
    `CMakePresets.json` と `CMakeUserPresets.json` のビルドのプリセットを
    一覧から選び、そのプリセットで configure をします。選んだプリセットは
    プロジェクトごとに覚え、Neovim を終わると忘れます。

:CxxBuild						*:CxxBuild*
    変更したファイルを保存し、選んであるプリセットでビルドします。まだ
    選んでいなければ、先に |:CxxPreset| と同じことをします。ビルドは裏で
    行い、出力を新しい |quickfix| リストに入れます。エラーがあれば、
    quickfix のウィンドウを開きます。

:CxxTidy [{action}]					*:CxxTidy*
    今のファイルを clang-tidy で調べ、結果を |vim.diagnostic| の診断として
    出します。変更があれば、先に保存します。{action} は `run`（調べる）
    か `clear`（結果を消す）で、省くと `run` です。
    `compile_commands.json` は、選んであるプリセットのビルドのフォルダー
    から探します。まだ選んでいなければ、ビルドのプリセットを順に見ます。
    診断の名前空間は `cxxkit.tidy` です。clang-tidy の診断だけ表示を
    変えるには、次のようにします。 >lua
        local ns = vim.api.nvim_create_namespace("cxxkit.tidy")
        vim.diagnostic.config({ virtual_text = false }, ns)
<

:[range]CxxAst						*:CxxAst*
    clangd に、カーソルの位置の AST（Clang の構文木）を尋ね、フローティ
    ングウィンドウに表示します。[range] を付けると、その行の範囲の AST
    を尋ねます。表示した行で <CR> を押すと、そのノードの位置へ移ります。
    clangd がつながっている必要があります。

:CxxDefine						*:CxxDefine*
    カーソルの位置にある関数の宣言から、対になるソースに定義の雛形を
    作ります。雛形は、宣言と同じ名前空間の中の終わりに入れます。その
    名前空間がソースに無ければ、ファイルの終わりに、名前空間の名前を
    付けて入れます。引数の既定の値、`static`、`virtual`、`override` は
    定義に書かないので、雛形でも省きます。定義がもうあれば、そこへ
    移ります。テンプレートと、純粋仮想関数には使えません。
    対になるソースが無ければ、先に |:CxxSwitch| で作ってください。
    C++ の Tree-sitter パーサーと、クエリ `cxxkit_define` を使います。
    クエリは、自分の `queries/cpp/cxxkit_define.scm` で置き換えられます
    （|treesitter-query|）。

:CxxBuildStop						*:CxxBuildStop*
    動いている configure、ビルド、テストを止めます。

:CxxTest						*:CxxTest*
    |:CxxBuild| と同じようにビルドしてから、ビルドのフォルダーにある
    GoogleTest のテストを全部動かします。テストは `ctest` で探すので、
    `gtest_discover_tests()` で登録してください。結果は、各テストの
    `TEST` の行の右端に表示し、失敗は新しい |quickfix| リストに入れます。
    結果はプロジェクトごとに覚え、あとで開いたファイルにも表示します。

:CxxTestNearest						*:CxxTestNearest*
    |:CxxTest| と同じですが、カーソルのある行か、その上にある、いちばん
    近いテストだけを動かします。

==============================================================================
4. キーマップ					*cxxkit-mappings*

cxxkit.nvim は、キーを割り当てません。次の |<Plug>| キーマップを用意する
ので、好きなキーに割り当ててください。 >lua
    vim.keymap.set("n", "<leader>o", "<Plug>(CxxSwitch)", { buf = 0 })
<

<Plug>(CxxSwitch)					*<Plug>(CxxSwitch)*
    |:CxxSwitch| と同じです。

<Plug>(CxxFuncLines)				*<Plug>(CxxFuncLines)*
    `:CxxFuncLines toggle` と同じです。

<Plug>(CxxTidy)						*<Plug>(CxxTidy)*
    `:CxxTidy run` と同じです。

<Plug>(CxxAst)						*<Plug>(CxxAst)*
    ノーマルモードでは |:CxxAst| と同じです。ビジュアルモードでは、選んだ
    行の範囲で |:CxxAst| を実行します。

<Plug>(CxxDefine)					*<Plug>(CxxDefine)*
    |:CxxDefine| と同じです。

<Plug>(CxxBuild)					*<Plug>(CxxBuild)*
    |:CxxBuild| と同じです。どのバッファでも使えます。

<Plug>(CxxTest)						*<Plug>(CxxTest)*
    |:CxxTest| と同じです。どのバッファでも使えます。

<Plug>(CxxTestNearest)				*<Plug>(CxxTestNearest)*
    |:CxxTestNearest| と同じです。

==============================================================================
5. ハイライト					*cxxkit-highlights*

CxxkitFunctionLines				*hl-CxxkitFunctionLines*
    関数の行数の表示。既定では Comment にリンクします。

CxxkitLongFunction				*hl-CxxkitLongFunction*
    長い関数の行数の表示。既定では DiagnosticWarn にリンクします。

CxxkitTestPassed				*hl-CxxkitTestPassed*
    成功したテストの表示。既定では DiagnosticOk にリンクします。

CxxkitTestFailed				*hl-CxxkitTestFailed*
    失敗したテストの表示。既定では DiagnosticError にリンクします。

CxxkitTestSkipped				*hl-CxxkitTestSkipped*
    飛ばしたテストの表示。既定では Comment にリンクします。

==============================================================================
6. Lua の関数					*cxxkit-lua*

`require("cxxkit")` で使える関数です。ここに書いた関数、コマンド、
|<Plug>| キーマップ、設定の名前、ハイライトグループの名前は、変えるときに
変更履歴で知らせます。`cxxkit.` で始まるほかのモジュール（`cxxkit.config`
など）は内部のもので、予告なく変わることがあります。

setup({opts})						*cxxkit-lua-setup()*
    |cxxkit.setup()| と同じです。

info()							*cxxkit-lua-info()*
    |:CxxkitInfo| と同じです。

 vim:tw=78:ts=8:noet:ft=help:norl:
```

## F.10 テスト

### scripts/minimal_init.lua

テストのときの Neovim の設定。（第38章）

```lua
-- テストのときに起動する Neovim の設定（第38章）
-- テストは、cxxkit.nvim のフォルダーを今のフォルダーにして動かす

local root = vim.fn.getcwd()

-- cxxkit.nvim そのものを runtimepath に加え、require("cxxkit.…") と queries\ を使えるようにする
vim.opt.runtimepath:append(root)

-- deps\mini.nvim（テストの道具）と、deps\（CI で作った C++ のパーサー deps\parser\ を置く）を加える
vim.opt.runtimepath:append(vim.fs.joinpath(root, "deps", "mini.nvim"))
vim.opt.runtimepath:append(vim.fs.joinpath(root, "deps"))

-- mini.test を用意する
require("mini.test").setup()
```

### tests/helpers.lua

テストで共通に使う関数。（第38章、書き換え：第39章）

```lua
-- いくつかのテストのファイルで使う関数（第38章）
local M = {}

-- C++ のパーサーのファイルのパス。見つからなければ nil
---@return string?
function M.cpp_parser_path()
  return vim.api.nvim_get_runtime_file("parser/cpp.*", false)[1]
end

-- C++ のパーサーが無ければ、このテストを飛ばす
function M.skip_without_cpp_parser()
  if not M.cpp_parser_path() then
    MiniTest.skip("C++ の Tree-sitter パーサーがありません")
  end
end

-- mini.test の子の Neovim に、setup() を足したもの（第39章）
---@class cxxkit.test.Child : MiniTest.child
---@field setup fun() まっさらな Neovim を起動し直す

-- 子の Neovim を作る。child.setup() で、まっさらな Neovim を起動し直す
---@return cxxkit.test.Child
function M.new_child()
  local child = MiniTest.new_child_neovim() --[[@as cxxkit.test.Child]]

  function child.setup()
    child.restart({ "-u", "scripts/minimal_init.lua" })
    -- 子には --clean が付くので、ふだんのパーサーのフォルダーが見えない。親が見つけたパスを渡す
    local parser = M.cpp_parser_path()
    if parser then
      child.lua("vim.treesitter.language.add('cpp', { path = ... })", { parser })
    end
    -- メッセージを画面に出さずに、_G.messages に貯める（あとで中身を確かめる）
    child.lua([[
      _G.messages = {}
      vim.notify = function(msg)
        table.insert(_G.messages, msg)
      end
    ]])
  end

  return child
end

-- 一時フォルダーを作り、files（ファイル名から行のリストへの表）を書き込む。フォルダーのパスを返す
---@param files table<string, string[]>
---@return string
function M.make_project(files)
  local dir = vim.fn.tempname()
  vim.fn.mkdir(dir, "p")
  for name, lines in pairs(files) do
    local path = vim.fs.joinpath(dir, name)
    vim.fn.mkdir(vim.fs.dirname(path), "p")
    vim.fn.writefile(lines, path)
  end
  return dir
end

return M
```

### tests/test_commands.lua

コマンドのテスト。（第38章）

```lua
-- コマンドのテスト。まっさらな子の Neovim で、利用者と同じようにコマンドを使う
local new_set = MiniTest.new_set
local eq = MiniTest.expect.equality

local helpers = dofile("tests/helpers.lua")
local child = helpers.new_child()

local T = new_set({
  hooks = {
    -- テストのたびに、子の Neovim を起動し直す。前のテストの状態が残らない
    pre_case = child.setup,
    -- 全部終わったら、子の Neovim を止める
    post_once = child.stop,
  },
})

-- 子の今のバッファの行
local function lines()
  return child.api.nvim_buf_get_lines(0, 0, -1, false)
end

T[":CxxPragmaOnce"] = new_set()

T[":CxxPragmaOnce"]["先頭のコメントの下に入れる"] = function()
  local dir = helpers.make_project({ ["a.h"] = { "// Copyright", "int f();" } })
  child.cmd("edit " .. vim.fn.fnameescape(vim.fs.joinpath(dir, "a.h")))
  child.cmd("CxxPragmaOnce")
  eq(lines(), { "// Copyright", "", "#pragma once", "", "int f();" })
end

T[":CxxPragmaOnce"]["ソースでは何もせず、知らせる"] = function()
  local dir = helpers.make_project({ ["a.cpp"] = { "int f() { return 0; }" } })
  child.cmd("edit " .. vim.fn.fnameescape(vim.fs.joinpath(dir, "a.cpp")))
  child.cmd("CxxPragmaOnce")
  eq(lines(), { "int f() { return 0; }" })
  eq(child.lua_get("_G.messages"), { "cxxkit: ヘッダーではないので、#pragma once を入れません" })
end

T[":CxxDefine"] = new_set()

-- word_counter.h と word_counter.cpp の小さな組
local project = {
  ["word_counter.h"] = {
    "#pragma once",
    "",
    "namespace textkit {",
    "",
    "class word_counter {",
    "public:",
    "    void add(std::string_view text);",
    "    bool contains(std::string_view word) const;",
    "};",
    "",
    "} // namespace textkit",
  },
  ["word_counter.cpp"] = {
    '#include "word_counter.h"',
    "",
    "namespace textkit {",
    "",
    "void word_counter::add(std::string_view text)",
    "{",
    "}",
    "",
    "} // namespace textkit",
  },
}

T[":CxxDefine"]["名前空間の終わりに雛形を入れる"] = function()
  helpers.skip_without_cpp_parser()
  local dir = helpers.make_project(project)
  child.cmd("edit " .. vim.fn.fnameescape(vim.fs.joinpath(dir, "word_counter.h")))
  child.api.nvim_win_set_cursor(0, { 8, 4 }) -- contains の行
  child.cmd("CxxDefine")

  eq(vim.fs.basename(child.api.nvim_buf_get_name(0)), "word_counter.cpp")
  eq(lines(), {
    '#include "word_counter.h"',
    "",
    "namespace textkit {",
    "",
    "void word_counter::add(std::string_view text)",
    "{",
    "}",
    "",
    "bool word_counter::contains(std::string_view word) const",
    "{",
    "}",
    "",
    "} // namespace textkit",
  })
  -- カーソルは { の行
  eq(child.api.nvim_win_get_cursor(0), { 10, 0 })
end

T[":CxxDefine"]["定義がもうあれば、そこへ移る"] = function()
  helpers.skip_without_cpp_parser()
  local dir = helpers.make_project(project)
  child.cmd("edit " .. vim.fn.fnameescape(vim.fs.joinpath(dir, "word_counter.h")))
  child.api.nvim_win_set_cursor(0, { 7, 4 }) -- add の行
  child.cmd("CxxDefine")

  eq(#lines(), 9) -- 何も足していない
  eq(child.api.nvim_win_get_cursor(0), { 5, 0 })
  eq(child.lua_get("_G.messages"), { "cxxkit: 定義はもうあります" })
end

return T
```

### tests/test_define.lua

宣言を読む関数のテスト。（第38章）

```lua
-- define.lua の、宣言を読む関数のテスト
-- バッファを作らずに、C++ のコードの文字列をパーサーに渡して試す
local new_set = MiniTest.new_set
local eq = MiniTest.expect.equality

local helpers = dofile("tests/helpers.lua")
local define = require("cxxkit.define")

-- code の中の、最初の関数の宣言を define.signature() で読む
-- 宣言が無ければ nil、読めなければ nil と理由を返す
local function signature_of(code)
  local root = vim.treesitter.get_string_parser(code, "cpp"):parse()[1]:root()
  local query = vim.treesitter.query.get("cpp", "cxxkit_define")
  for _, match in query:iter_matches(root, code) do
    local nodes = {}
    for id, list in pairs(match) do
      nodes[query.captures[id]] = list[1]
    end
    if nodes.declaration then
      return define.signature(nodes.declaration, nodes["function"], code)
    end
  end
  return nil
end

local T = new_set()

T["head()"] = new_set({
  parametrize = {
    {
      "namespace textkit {\nclass word_counter {\npublic:\n    bool contains(std::string_view word) const;\n};\n}",
      "bool word_counter::contains(std::string_view word) const",
    },
    {
      "class person {\n    const std::string& name() const;\n};",
      "const std::string& person::name() const",
    },
    {
      "class word_counter {\n    static word_counter from_file(const std::string& path);\n};",
      "word_counter word_counter::from_file(const std::string& path)",
    },
    {
      "class word_counter {\n    explicit word_counter(std::size_t reserve);\n};",
      "word_counter::word_counter(std::size_t reserve)",
    },
    {
      "class circle : public shape {\n    void draw() const override;\n};",
      "void circle::draw() const",
    },
    {
      "std::vector<std::string> split_lines(std::string_view text, bool keep_empty = false);",
      "std::vector<std::string> split_lines(std::string_view text, bool keep_empty)",
    },
    {
      "class a {\n    int f(int x,\n          int y);\n};",
      "int a::f(int x, int y)",
    },
  },
})

T["head()"]["宣言から定義の 1 行目を作る"] = function(code, expected)
  helpers.skip_without_cpp_parser()
  eq(define.head(signature_of(code), false), expected)
end

T["head()"]["名前空間の名前を付ける"] = function()
  helpers.skip_without_cpp_parser()
  local sig = signature_of("namespace textkit {\nstd::string_view trim(std::string_view text);\n}")
  eq(define.head(sig, true), "std::string_view textkit::trim(std::string_view text)")
  eq(define.head(sig, false), "std::string_view trim(std::string_view text)")
end

T["signature()"] = new_set()

T["signature()"]["テンプレートは断る"] = function()
  helpers.skip_without_cpp_parser()
  local sig, reason = signature_of("template <typename T>\nclass box {\n    T get() const;\n};")
  eq(sig, nil)
  eq(reason, "テンプレートには対応していません")
end

T["signature()"]["純粋仮想関数は断る"] = function()
  helpers.skip_without_cpp_parser()
  -- パーサーの版によって、宣言として読まれて断られるか、宣言として見つからないかのどちらか
  eq(signature_of("class shape {\n    virtual void draw() const = 0;\n};"), nil)
end

T["signature()"]["関数の本体の中の宣言は対象にしない"] = function()
  helpers.skip_without_cpp_parser()
  eq(signature_of("void f()\n{\n    int g(int x);\n}"), nil)
end

return T
```

### tests/test_presets.lua

プリセットを読む関数のテスト。（第38章）

```lua
-- presets.lua のテスト。ファイルも画面も使わないので、子の Neovim は要らない
local new_set = MiniTest.new_set
local eq = MiniTest.expect.equality

local presets = require("cxxkit.presets")

-- プロジェクトのフォルダーの例。Windows でも Linux でも絶対パスになるように、今のフォルダーから作る
local ROOT = vim.fs.joinpath(vim.fs.normalize(vim.fn.getcwd()), "textkit")

local T = new_set()

T["decode()"] = new_set()

T["decode()"]["JSON のオブジェクトを読む"] = function()
  eq(presets.decode('{ "version": 6 }'), { version = 6 })
end

T["decode()"]["先頭の BOM を除く"] = function()
  eq(presets.decode('\239\187\191{ "version": 6 }'), { version = 6 })
end

T["decode()"]["壊れた JSON では nil とメッセージを返す"] = function()
  local data, err = presets.decode('{ "version": ')
  eq(data, nil)
  eq(type(err), "string")
end

T["decode()"]["オブジェクトでなければ nil を返す"] = function()
  local data, err = presets.decode([["hello"]])
  eq(data, nil)
  eq(err, "JSON のオブジェクトではありません")
end

T["field()"] = new_set()

-- 受け継ぎのある 3 つのプリセット。c は b を、b は a を受け継ぐ
local by_name = {
  a = { name = "a", generator = "Ninja", binaryDir = "out/a" },
  b = { name = "b", inherits = "a", binaryDir = "out/b" },
  c = { name = "c", inherits = { "b" } },
}

T["field()"]["自分の値を先に使う"] = function()
  eq(presets.field(by_name, by_name.b, "binaryDir"), "out/b")
end

T["field()"]["受け継いだ先をたどる"] = function()
  eq(presets.field(by_name, by_name.c, "binaryDir"), "out/b")
  eq(presets.field(by_name, by_name.c, "generator"), "Ninja")
end

T["field()"]["どこにも無ければ nil"] = function()
  eq(presets.field(by_name, by_name.c, "toolset"), nil)
end

T["field()"]["受け継ぎが輪になっていても止まる"] = function()
  local loop = {
    x = { name = "x", inherits = "y" },
    y = { name = "y", inherits = "x" },
  }
  eq(presets.field(loop, loop.x, "binaryDir"), nil)
end

-- 同じテストを、引数を変えて何度も動かす。引数は、テストの関数に渡る
T["expand_binary_dir()"] = new_set({
  parametrize = {
    { "${sourceDir}/out/${presetName}", ROOT .. "/out/msvc-debug" },
    { "out/${presetName}", ROOT .. "/out/msvc-debug" },
    { "$env{HOME}/out", nil },
    { "${unknown}/out", nil },
  },
})

T["expand_binary_dir()"]["マクロを展開する"] = function(value, expected)
  eq(presets.expand_binary_dir(value, ROOT, "msvc-debug"), expected)
end

T["build_presets()"] = new_set()

T["build_presets()"]["hidden を除き、configure のプリセットと組にする"] = function()
  local files = {
    {
      configurePresets = {
        { name = "base", hidden = true, binaryDir = "${sourceDir}/out/${presetName}" },
        { name = "msvc-debug", inherits = "base", displayName = "MSVC Debug" },
      },
      buildPresets = {
        { name = "hidden-build", hidden = true, configurePreset = "msvc-debug" },
        { name = "msvc-debug", configurePreset = "msvc-debug" },
      },
    },
  }
  eq(presets.build_presets(files, ROOT), {
    {
      name = "msvc-debug",
      configure = "msvc-debug",
      label = "MSVC Debug",
      binary_dir = ROOT .. "/out/msvc-debug",
    },
  })
end

T["build_presets()"]["configure のプリセットが無いビルドは除く"] = function()
  local files = { { buildPresets = { { name = "lonely", configurePreset = "missing" } } } }
  eq(presets.build_presets(files, ROOT), {})
end

return T
```

### tests/test_tidy.lua

clang-tidy の出力を読む関数のテスト。（第38章）

```lua
-- tidy.lua の、clang-tidy の出力を読む関数のテスト
local new_set = MiniTest.new_set
local eq = MiniTest.expect.equality

local tidy = require("cxxkit.tidy")
local severity = vim.diagnostic.severity

local T = new_set()

T["parse()"] = new_set()

T["parse()"]["警告の行を読む"] = function()
  local text = [=[C:\src\textkit\src\word_counter.cpp:12:5: warning: use nullptr [modernize-use-nullptr]]=]
  eq(tidy.parse(text), {
    {
      file = [[C:\src\textkit\src\word_counter.cpp]],
      lnum = 12,
      col = 5,
      severity = severity.WARN,
      message = "use nullptr",
      code = "modernize-use-nullptr",
    },
  })
end

T["parse()"]["note にはチェックの名前が無い"] = function()
  local diagnostics = tidy.parse("a.cpp:3:1: note: previous declaration is here")
  eq(diagnostics[1].severity, severity.HINT)
  eq(diagnostics[1].message, "previous declaration is here")
  eq(diagnostics[1].code, nil)
end

T["parse()"]["チェックの名前が 2 つ付いた警告"] = function()
  local diagnostics = tidy.parse("a.cpp:1:1: warning: x [cert-err58-cpp,misc-foo]")
  eq(diagnostics[1].code, "cert-err58-cpp,misc-foo")
end

T["parse()"]["fatal error はエラーにする"] = function()
  local diagnostics = tidy.parse("a.cpp:1:10: fatal error: 'gtest/gtest.h' file not found [clang-diagnostic-error]")
  eq(diagnostics[1].severity, severity.ERROR)
end

T["parse()"]["診断でない行と、行末の CR を読み飛ばす"] = function()
  local text = table.concat({
    "12 warnings generated.\r",
    "a.cpp:7:3: warning: x [readability-y]\r",
    "    int* p = 0;\r",
    "             ^\r",
    "Suppressed 11 warnings (11 in non-user code).\r",
  }, "\n")
  local diagnostics = tidy.parse(text)
  eq(#diagnostics, 1)
  eq(diagnostics[1].code, "readability-y")
end

T["parse()"]["空の出力では空のリスト"] = function()
  eq(tidy.parse(""), {})
end

return T
```

### tests/test_startup.lua

起動の軽さを守るテスト。（第40章）

```lua
-- 起動の軽さを守るテスト（第40章）
-- plugin/ と ftplugin/ のファイルが、cxxkit のモジュールを読み込まないことを確かめる
local new_set = MiniTest.new_set
local eq = MiniTest.expect.equality

local helpers = dofile("tests/helpers.lua")
local child = helpers.new_child()

local T = new_set({
  hooks = {
    pre_case = child.setup,
    post_once = child.stop,
  },
})

-- 子の Neovim で読み込まれている、cxxkit のモジュールの名前（並べ替えたもの）
local function loaded_modules()
  return child.lua([[
    local names = {}
    for name in pairs(package.loaded) do
      if name == "cxxkit" or vim.startswith(name, "cxxkit.") then
        table.insert(names, name)
      end
    end
    table.sort(names)
    return names
  ]])
end

T["plugin/cxxkit.lua はコマンドを作るだけで、モジュールを読み込まない"] = function()
  child.cmd("runtime plugin/cxxkit.lua")
  eq(child.fn.exists(":CxxBuild"), 2)
  eq(loaded_modules(), {})
end

T["C++ のファイルを開いても、モジュールを読み込まない"] = function()
  local dir = helpers.make_project({ ["a.cpp"] = { "int f() { return 0; }" } })
  child.cmd("edit " .. vim.fn.fnameescape(vim.fs.joinpath(dir, "a.cpp")))
  eq(child.fn.exists(":CxxSwitch"), 2)
  eq(loaded_modules(), {})
end

T["setup() で読み込むのは cxxkit と cxxkit.config だけ"] = function()
  child.lua([[require("cxxkit").setup({ tidy = { on_save = true } })]])
  eq(loaded_modules(), { "cxxkit", "cxxkit.config" })
end

return T
```

### .github/workflows/test.yml

GitHub Actions で Windows と Linux のテストを動かす。（第38章）

```yaml
# GitHub に push したり、プルリクエストを作ったりしたときに、テストを動かす（第38章）
name: test

on:
  push:
  pull_request:

jobs:
  test:
    strategy:
      # 片方の OS で失敗しても、もう片方は最後まで動かす
      fail-fast: false
      matrix:
        os: [windows-latest, ubuntu-latest]
    runs-on: ${{ matrix.os }}
    steps:
      - uses: actions/checkout@v7

      - name: Neovim を入れる
        uses: rhysd/action-setup-vim@v1
        with:
          neovim: true
          version: v0.13.0

      - name: mini.nvim を取ってくる
        run: git clone --filter=blob:none --branch stable https://github.com/nvim-mini/mini.nvim deps/mini.nvim

      # Linux だけ、C++ の Tree-sitter パーサーを作る。Windows では、パーサーの要るテストを飛ばす
      - name: C++ のパーサーを作る
        if: runner.os == 'Linux'
        run: |
          git clone --depth 1 https://github.com/tree-sitter/tree-sitter-cpp deps/tree-sitter-cpp
          mkdir -p deps/parser
          cc -shared -fPIC -O2 -I deps/tree-sitter-cpp/src \
            deps/tree-sitter-cpp/src/parser.c deps/tree-sitter-cpp/src/scanner.c \
            -o deps/parser/cpp.so

      - name: テストを動かす
        run: nvim --headless --noplugin -u scripts/minimal_init.lua -c "lua MiniTest.run()"
```

## F.11 公開のためのファイル

### README.md

GitHub の最初の画面に出る説明。（第41章）

````markdown
# cxxkit.nvim

Windows で CMake と clangd を使って C++ を書くときの、Neovim の中の小さな作業を助けるプラグインです。
clangd、clang-format、clang-tidy、CMake、GoogleTest を、Neovim からつなぎます。

## できること

| コマンド | すること |
|---|---|
| `:CxxSwitch` | ヘッダーとソースを切り替える |
| `:CxxPragmaOnce` | ヘッダーの先頭に `#pragma once` を入れる |
| `:CxxFuncLines` | 関数ごとの行数を表示する |
| `:CxxFormat` | clang-format で整形する |
| `:CxxPreset` `:CxxBuild` `:CxxBuildStop` | CMake のプリセットを選び、裏でビルドする |
| `:CxxTest` `:CxxTestNearest` | GoogleTest のテストを動かし、結果を表示する |
| `:CxxTidy` | clang-tidy の結果を診断として出す |
| `:CxxAst` | カーソルの位置の AST を表示する |
| `:CxxDefine` | 関数の宣言から、定義の雛形を作る |

## 必要なもの

- Neovim 0.13 以上
- 使う機能に応じて：clangd、clang-format、clang-tidy、CMake（`CMakePresets.json` を使います）、
  C++ の Tree-sitter パーサー（`:CxxFuncLines` と `:CxxDefine`）

足りないものは、`:checkhealth cxxkit` で確かめられます。

Windows 11 で作り、テストは Windows と Linux で動かしています。

## 入れ方

[lazy.nvim](https://github.com/folke/lazy.nvim) では、次のように書きます。

```lua
{
  "<ユーザー名>/cxxkit.nvim",
  version = "^1.0.0",
  ---@type cxxkit.Options
  opts = {},
}
```

Neovim に組み込みの `vim.pack` では、次のように書きます。

```lua
vim.pack.add({
  { src = "https://github.com/<ユーザー名>/cxxkit.nvim", version = vim.version.range("1") },
})
require("cxxkit").setup({})
```

`setup()` は呼ばなくても、既定の設定で動きます。

## 設定

```lua
require("cxxkit").setup({
  -- 対になるファイルを探すとき、中に入らないフォルダーの名前
  skip_dirs = { "build", "out", "third_party" },
  -- 保存するたびに clang-tidy で調べる
  tidy = { on_save = true },
})
```

すべての項目と既定の値は `:help cxxkit-config` にあります。

## キーマップ

cxxkit.nvim は、キーを割り当てません。`<Plug>` のキーマップを、好きなキーに割り当ててください。

```lua
-- after/ftplugin/cpp.lua
vim.keymap.set("n", "<leader>o", "<Plug>(CxxSwitch)", { buf = 0 })
```

一覧は `:help cxxkit-mappings` にあります。

## 変更履歴

[CHANGELOG.md](CHANGELOG.md) にあります。版の番号は [セマンティック バージョニング](https://semver.org/lang/ja/) に従います。

## ライセンス

[MIT](LICENSE)
````

### CHANGELOG.md

版ごとの変更。（第41章）

```markdown
# 変更履歴

cxxkit.nvim の変更点を、新しいものから順に書きます。
書き方は [Keep a Changelog](https://keepachangelog.com/ja/1.1.0) にならい、
版の番号は [セマンティック バージョニング](https://semver.org/lang/ja/) に従います。
公開しているもの（`:help cxxkit-lua` に書いたもの）を変えたときは、必ずここに書きます。

## [Unreleased]

## [1.0.0] - 2026-12-11

最初の公開です。

### 追加

- `:CxxSwitch`：ヘッダーとソースを切り替える。clangd がつながっていれば clangd に尋ねる
- `:CxxPragmaOnce`：ヘッダーの先頭に `#pragma once` を入れる
- `:CxxFuncLines`：関数ごとの行数を表示する
- `:CxxFormat`：clang-format で、裏で整形する
- `:CxxPreset`、`:CxxBuild`、`:CxxBuildStop`：CMake のプリセットを選び、裏でビルドする
- `:CxxTest`、`:CxxTestNearest`：GoogleTest のテストを動かし、結果を表示する
- `:CxxTidy`：clang-tidy の結果を診断として出す
- `:CxxAst`：clangd に AST を尋ねて表示する
- `:CxxDefine`：関数の宣言から、定義の雛形を作る
- `:CxxkitInfo` と `:checkhealth cxxkit`
- `setup()` の設定と、`cxxkit.Options` の型の注釈
- `<Plug>` のキーマップと、ハイライトグループ

[Unreleased]: https://github.com/<ユーザー名>/cxxkit.nvim/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/<ユーザー名>/cxxkit.nvim/releases/tag/v1.0.0
```

### LICENSE

ライセンス（MIT）。（第41章）

```text
MIT License

Copyright (c) 2026 <あなたの名前>

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### .gitignore

Git で記録しないもの。（第31章、書き換え：第38章）

```text
doc/tags
# テストで使うもの（第38章）。scripts\minimal_init.lua が読み込む
deps/
```

### DESIGN.md

設計メモ。（第32章、書き換え：第33章、第34章、第35章、第36章、第37章、第38章、第39章、第40章、第41章）

```markdown
# cxxkit.nvim 設計メモ

## 目的

Windows で CMake と clangd を使って C++ を書くときの、Neovim の中の小さな作業をまとめて助ける。
大きな IDE の代わりではなく、すでにある道具（clangd、clang-format、clang-tidy、CMake、GoogleTest）を
Neovim からつなぐ「接着剤」にする。

## 機能と、作る章

| 機能 | コマンド | 使う外部の道具 | 章 |
|---|---|---|---|
| ヘッダーとソースの切り替え | `:CxxSwitch` | （clangd があれば使う） | 27, 36 |
| `#pragma once` の挿入 | `:CxxPragmaOnce` | なし | 28 |
| 関数の行数の表示 | `:CxxFuncLines` | Tree-sitter（cpp） | 29 |
| 整形 | `:CxxFormat` | clang-format | 30 |
| プリセットの選択とビルド | `:CxxPreset` `:CxxBuild` `:CxxBuildStop` | CMake | 33 |
| テストの実行と結果の表示 | `:CxxTest` `:CxxTestNearest` | GoogleTest の実行ファイル | 34 |
| 静的解析の結果を診断に出す | `:CxxTidy` | clang-tidy | 35 |
| clangd の拡張の利用、AST の表示 | `:CxxAst` | clangd | 36 |
| 宣言から定義の雛形を作る | `:CxxDefine` | Tree-sitter（cpp） | 37 |

## モジュール

| モジュール | 役割 | 公開 |
|---|---|---|
| `cxxkit` (`init.lua`) | 利用者が呼ぶ関数（`setup()`、`info()`） | 公開 |
| `cxxkit.config` | 設定の既定の値、重ね合わせ、確かめ | 内部 |
| `cxxkit.project` | プロジェクトのフォルダーを見つける。プロジェクトごとの状態 | 内部 |
| `cxxkit.log` | メッセージを出す | 内部 |
| `cxxkit.ui` | フローティングウィンドウ | 内部 |
| `cxxkit.health` | `:checkhealth cxxkit` | （Neovim が呼ぶ） |
| 機能ごとのモジュール | `switch`、`header`、`funclines`、`format`、（33 章から）`presets`、`build`、`test`、`tidy`、`lsp`、`define` | 内部 |

- 公開するもの：`require("cxxkit")` の関数、コマンド、`<Plug>` のキーマップ、設定の名前、ハイライトグループの名前。
  変えるときは、変更履歴に書き、古い名前もしばらく使えるようにする。
- 内部のもの：上記以外のすべて。予告なく変えてよい。
- 外部の道具を動かすモジュールと、その出力を読み解く関数を分ける。読み解く関数は、文字列を受け取って
  テーブルを返すだけにし、Neovim の画面やバッファに触れない（第38章でテストしやすくするため）。

## 状態

| 状態 | 置き場所 | 消えるとき |
|---|---|---|
| 設定 | `cxxkit.config` の `options` | `:restart`、`:Reload cxxkit` |
| プロジェクトごとの状態（選んだプリセット、テストの一覧と結果など） | `cxxkit.project.state(root)` | 同上 |
| バッファごとの状態（行数の表示、整形中や clang-tidy のプロセス） | 各モジュールの、バッファ番号がキーのテーブル | バッファが消えたとき（`BufWipeout`） |

- clang-tidy の結果は、名前空間 `cxxkit.tidy` で `vim.diagnostic` に預ける（第35章）。自分では持たない。
- 状態はファイルに保存しない。Neovim を起動し直したら、プリセットは選び直し、テストの結果は消える。

## 決まり

- メッセージは `cxxkit.log` で出す。どのメッセージにも「cxxkit: 」が付く。
- 利用者の操作の誤り（ヘッダーでないファイルで `:CxxPragmaOnce` など）は、エラーにせず、メッセージで知らせる。
- プログラムの誤りと、設定の誤りは `error()` にする。
- 時間のかかる外部の道具は、必ず非同期で動かす。終わったときの処理は `vim.schedule()` の中で行う。
- モジュールどうしの `require()` は、関数の中で行う（第26章の `:Reload` のため）。
- 機能ごとの設定は、`build = { ... }` のように、機能の名前のテーブルにまとめる。
- プロジェクト全体にかかわるコマンド（`:CxxPreset` など）は `plugin/` で作り、どのバッファでも使えるようにする。
  1 つのファイルにかかわるコマンド（`:CxxSwitch` など）は `ftplugin/` で、C と C++ のバッファにだけ作る。
- いくつかの非同期の処理を順に行うときは `vim.async` を使う（第33章から）。
- 1 つのプロジェクトで同時に動かすタスクは 1 つまで（ビルドとテストで共有する。`cxxkit.build.start()`）。
- clangd への問い合わせは `cxxkit.lsp` にまとめる（第36章）。clangd がつながっていなくても、ほかの機能は動くようにする。
  clangd に頼る機能は、つながっているかを使うときに確かめる（起動のときには確かめない）。
- Tree-sitter のクエリは `queries/cpp/*.scm` に書き、名前は `cxxkit_` で始める（第37章）。パターンが 1 つの小さなクエリ（第29章の行数の表示）は、Lua の中に書いてもよい。
  利用者は、自分の `queries/cpp/` に同じ名前のファイルを置いて、クエリを置き換えたり足したりできる。
- テストは `tests/test_*.lua` に、mini.test で書く（第38章）。出力やノードを読む関数は、親の Neovim でそのまま試す。
  コマンドは、テストのたびに起動し直す子の Neovim で、利用者と同じように使って試す。
- 公開の関数（`M.` の関数）と、モジュールの外に渡るテーブルには、LuaCATS の注釈を付ける（第39章）。型の名前は `cxxkit.` で始める。
  利用者が `setup()` に渡す設定の型は `cxxkit.Options`（項目はすべて省略できる）、重ねたあとの今の設定は `cxxkit.Config` とする。型の注釈は実行のときには何もしないので、利用者の設定は今までどおり `vim.validate()` でも確かめる。
- 起動のときに読み込むのは、`plugin/cxxkit.lua` と、利用者が `setup()` を呼んだときの `cxxkit` と `cxxkit.config` だけにする（第40章）。
  `plugin/` と `ftplugin/` のファイルは、コマンドとキーマップと autocmd を作るだけにして、モジュールの `require()` は、それらが使われたときに行う。`tests/test_startup.lua` で確かめる。
- autocmd は、バッファごと（`buf`）に作り、使う機能を有効にしたバッファにだけ作る。`TextChanged` のように何度も起きるイベントでは、すぐに処理せず、止まってから少し待って行う（第29章の行数の表示）。
- 速くするための変更は、測ってから行う。起動は `--startuptime`、動いているときは `vim.uv.hrtime()` と `jit.p` で測る。

## 版と公開（第41章）

- 版の番号はセマンティック バージョニング（`MAJOR.MINOR.PATCH`）に従う。タグは `v1.2.3` の形にする。
  - MAJOR：公開しているものを、利用者の設定が壊れる形で変えたとき（名前を変える、なくす、意味を変える）。必要な Neovim の版を上げたときも含める。
  - MINOR：公開しているものを足したとき（コマンド、設定の項目、`<Plug>` のキーマップなど）。
  - PATCH：公開しているものを変えない、不具合の修正。
- 変えた点は、すぐに `CHANGELOG.md` の `[Unreleased]` に書く。
- 公開しているものの名前を変えるときは、次の MAJOR まで古い名前も使えるようにし、`vim.deprecate()` で知らせる。
- 出す手順：テストが Windows と Linux で通る → `CHANGELOG.md` の `[Unreleased]` を版の番号と日付に変える → コミット →
  `git tag -a vX.Y.Z` → タグを push → GitHub の Releases に、変更履歴のその版の部分を書く。
```

## 参照した情報源

- 本書のサンプル `samples/cxxkit.nvim/ch41`（この付録のファイルはすべてここから写したもの）
- 各ファイルの説明と参照した資料は、表の「書いた章」「書き換えた章」の各章の本文と「参照した情報源」を見てください
- `:help 'runtimepath'`、`:help lua-plugin`（プラグインのフォルダーの役割）
