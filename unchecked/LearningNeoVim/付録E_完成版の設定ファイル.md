# 付録E 完成版の設定ファイル

> **この付録のねらい**：第3部から章ごとに育ててきた自分の設定（`~\AppData\Local\nvim`）の、第43章を終えた時点の全体を載せます。本文のどこを読み返せばよいかも、ファイルごとに示します。

本文では、設定を章ごとに少しずつ書き足してきました。途中の章で書いたものが、あとの章で書き換えられていることもあります。この付録のファイルは、そうした変更をすべて反映した最後の形です。本書のサンプルの `samples/nvim-config/ch43` と同じものです。

## E.1 フォルダーの構成

```text
~\AppData\Local\nvim\
├── init.lua
├── after\
│   └── ftplugin\
│       ├── cpp.lua
│       └── lua.lua
├── compiler\
│   └── cmake.lua
├── lsp\
│   ├── clangd.lua
│   └── lua_ls.lua
├── lua\
│   └── my\
│       ├── autocmds.lua
│       ├── commands.lua
│       ├── keymaps.lua
│       ├── lazy.lua
│       ├── lsp.lua
│       ├── options.lua
│       ├── textkit.lua
│       ├── tools.lua
│       └── plugins\
│           ├── colorscheme.lua
│           ├── completion.lua
│           ├── cxxkit.lua
│           ├── dap.lua
│           ├── git.lua
│           ├── lazydev.lua
│           ├── minitest.lua
│           ├── telescope.lua
│           ├── treesitter.lua
│           └── ui.lua
├── scripts\
│   └── startuptime.lua
└── snippets\
    └── cpp.json
```

`lazy-lock.json` は、lazy.nvim が自動で作るファイルなので載せていません（第18章）。プラグインの版をそろえたいときは、自分の `lazy-lock.json` を Git で記録しておきます。

## E.2 ファイルの一覧

「書いた章」はそのファイルを初めて作った章、「書き換えた章」はあとで中身を変えた章です。第12章から第16章までは、`after/ftplugin/` のファイルを除いて設定を `init.lua` 1 つに書き、第17章で役割ごとのファイルに分けました。そのため `lua/my/` の下のファイルは「書いた章」が 17 になっています。オプションは第14章、キーマップは第14章、autocmd とユーザーコマンドは第15章で書いたものが元です。

| ファイル | 役割 | 書いた章 | 書き換えた章 |
|---|---|---|---|
| `init.lua` | 設定の入り口。リーダーキーを決め、lua/my/ の下のファイルを読み込む | 12 | 14〜18, 20 |
| `lua/my/options.lua` | オプション | 17 | なし |
| `lua/my/keymaps.lua` | キーマップ | 17 | 23, 25, 33, 34 |
| `lua/my/autocmds.lua` | autocmd | 17 | 25 |
| `lua/my/commands.lua` | ユーザーコマンド | 17 | 26, 40, 42, 43 |
| `lua/my/tools.lua` | 自分で作った小さな関数 | 17 | 40 |
| `lua/my/lsp.lua` | LSP と診断の表示、LspAttach のキーマップ | 20 | 25, 39 |
| `lua/my/lazy.lua` | lazy.nvim の準備と読み込み | 18 | 41 |
| `lua/my/textkit.lua` | textkit の DLL を LuaJIT の FFI で呼ぶ | 42 | なし |
| `lua/my/plugins/colorscheme.lua` | カラースキーム | 18 | なし |
| `lua/my/plugins/ui.lua` | ステータスラインなどの見た目 | 18 | なし |
| `lua/my/plugins/treesitter.lua` | Tree-sitter | 19 | なし |
| `lua/my/plugins/completion.lua` | 補完（blink.cmp） | 21 | なし |
| `lua/my/plugins/telescope.lua` | ファジーファインダー（telescope.nvim） | 22 | なし |
| `lua/my/plugins/dap.lua` | デバッガー（nvim-dap、codelldb） | 24 | なし |
| `lua/my/plugins/git.lua` | Git（gitsigns.nvim） | 25 | なし |
| `lua/my/plugins/cxxkit.lua` | 自作の cxxkit.nvim | 26 | 35, 39, 41 |
| `lua/my/plugins/minitest.lua` | プラグインのテストを Neovim の中から動かす | 38 | なし |
| `lua/my/plugins/lazydev.lua` | lua-language-server に Neovim の API を教える | 39 | なし |
| `lsp/clangd.lua` | clangd の設定 | 20 | なし |
| `lsp/lua_ls.lua` | lua-language-server の設定 | 39 | なし |
| `after/ftplugin/cpp.lua` | C++ のファイルだけの設定とキーマップ | 12 | 14, 19, 23, 27, 29, 34, 35, 36, 37 |
| `after/ftplugin/lua.lua` | Lua のファイルだけの設定（字下げを 2 文字にする） | 14 | なし |
| `compiler/cmake.lua` | `:compiler cmake` の設定 | 23 | なし |
| `snippets/cpp.json` | C++ のスニペット | 21 | なし |
| `scripts/startuptime.lua` | 起動時間のログをまとめるスクリプト | 40 | なし |

## E.3 使う前に確かめること

この設定は、本書の手順で入れたものが揃っていることを前提にしています。別のパソコンにそのまま持っていくときは、次を確かめてください。

1. **外部のツール**：Git、ripgrep、fd、LLVM（clangd、clang-format、clang-cl）、lua-language-server、`tree-sitter.exe` が PATH から見つかること。入れ方の一覧は付録D の D.2 にあります。
2. **Visual Studio 2026**：［C++ によるデスクトップ開発］のワークロード。ビルドとデバッグは、Developer PowerShell から起動した Neovim で行います（付録D の D.7）。
3. **codelldb**：`%LOCALAPPDATA%\codelldb\extension\adapter\codelldb.exe` があること。別の場所に置いたなら、`lua/my/plugins/dap.lua` の `command` を直します（第24章）。
4. **cxxkit.nvim**：`lua/my/plugins/cxxkit.lua` の `<ユーザー名>` を自分の GitHub のユーザー名に変えること。`dev = true` のあいだは、`~\src\cxxkit.nvim` に手元のリポジトリーがあること（第41章）。
5. **textkit**：`lua/my/textkit.lua` と、`commands.lua` の textkit のコマンドは、`~\src\textkit` をビルドした DLL と実行ファイルを使います（第42章、第43章）。textkit が無くても、`:TopWords` と `:TextkitPush` がエラーを出すだけで、ほかの設定には影響しません。

初めて起動すると、lazy.nvim が自分自身とプラグインを GitHub から取ってきます。終わったら Neovim を起動し直し、`:checkhealth` で問題が無いかを確かめます。

## E.4 入り口

### init.lua

設定の入り口。リーダーキーを決め、lua/my/ の下のファイルを読み込む。（第12章、書き換え：第14〜18章、第20章）

```lua
-- Neovim の設定の入り口。中身は lua/my/ の下のファイルに分けてある

-- リーダーキーをスペースにする（<leader> を使うキーマップより先に書く）
vim.g.mapleader = " "
vim.g.maplocalleader = " "

require("my.options")
require("my.keymaps")
require("my.autocmds")
require("my.commands")
require("my.lsp")
require("my.lazy")
```

## E.5 基本の設定（lua/my/）

### lua/my/options.lua

オプション。（第17章）

```lua
-- オプション

-- 使わないプロバイダーを無効にする
vim.g.loaded_python3_provider = 0
vim.g.loaded_node_provider = 0
vim.g.loaded_perl_provider = 0
vim.g.loaded_ruby_provider = 0

-- 表示
vim.o.number = true          -- 行番号を表示する
vim.o.cursorline = true      -- カーソルのある行を強調する
vim.o.signcolumn = "yes"     -- 行番号の左に、記号を表示する列を常に確保する
vim.o.scrolloff = 5          -- カーソルの上下に、最低 5 行は表示しておく
vim.o.list = true            -- タブや行末の空白を記号で表示する
vim.o.splitright = true      -- :vsplit で新しいウィンドウを右に開く
vim.o.splitbelow = true      -- :split で新しいウィンドウを下に開く

-- 検索
vim.o.ignorecase = true      -- 大文字と小文字を区別しない
vim.o.smartcase = true       -- ただし、パターンに大文字があれば区別する

-- インデント（.editorconfig があるプロジェクトでは、そちらが優先される）
vim.o.expandtab = true       -- タブの代わりに空白を入れる
vim.o.shiftwidth = 4         -- >> や自動インデントの幅
vim.o.tabstop = 4            -- ファイル中のタブ文字を 4 桁で表示する

-- 編集
vim.o.undofile = true        -- 取り消しの履歴をファイルに保存する
vim.o.foldlevelstart = 99    -- ファイルを開いたとき、折りたたみをすべて開いておく

-- :grep で ripgrep を使う（.gitignore や .ignore に書いたファイルは検索しない）
vim.o.grepprg = "rg --vimgrep --smart-case"

-- gf や :find で、ヘッダーとソースを探すフォルダー
vim.o.path = ".,,include/**,src,app"
```

### lua/my/keymaps.lua

キーマップ。（第17章、書き換え：第23章、第25章、第33章、第34章）

```lua
-- キーマップ

local tools = require("my.tools")

-- ウィンドウの移動（第5章の <C-w>h などを短くする）
vim.keymap.set("n", "<C-h>", "<C-w>h", { desc = "左のウィンドウへ移動" })
vim.keymap.set("n", "<C-j>", "<C-w>j", { desc = "下のウィンドウへ移動" })
vim.keymap.set("n", "<C-k>", "<C-w>k", { desc = "上のウィンドウへ移動" })
vim.keymap.set("n", "<C-l>", "<C-w>l", { desc = "右のウィンドウへ移動" })

-- 検索の強調表示と追加のカーソルを消す（<C-l> の既定の機能の代わり）
vim.keymap.set(
  "n",
  "<Esc>",
  '<Cmd>nohlsearch<Bar>call nvim_buf_clear_namespace(0, nvim_create_namespace("nvim.multicursor"), 0, -1)<CR>',
  { desc = "検索の強調表示と追加のカーソルを消す" }
)

-- Windows のクリップボードとやり取りする
vim.keymap.set({ "n", "x" }, "<leader>y", '"+y', { desc = "クリップボードにコピー" })
vim.keymap.set("n", "<leader>Y", '"+y$', { desc = "行末までクリップボードにコピー" })
vim.keymap.set({ "n", "x" }, "<leader>p", '"+p', { desc = "クリップボードから貼り付け" })
vim.keymap.set({ "n", "x" }, "<leader>P", '"+P', { desc = "クリップボードからカーソルの前に貼り付け" })

-- 相対的な行番号の表示を切り替える
vim.keymap.set("n", "<leader>tr", function()
  vim.o.relativenumber = not vim.o.relativenumber
end, { desc = "相対的な行番号の表示を切り替える" })

-- カーソルの下の識別子を数える（第16章）
vim.keymap.set("n", "<leader>cw", tools.count_word, { desc = "カーソルの下の識別子を数える" })

-- 変更したバッファをすべて保存し、裏でビルドする（cxxkit.nvim、第33章。第23章の :make から替えた）
vim.keymap.set("n", "<leader>m", "<Plug>(CxxBuild)", { desc = "保存して裏でビルドする" })

-- ビルドのプリセットを選び直す（cxxkit.nvim、第33章）
vim.keymap.set("n", "<leader>M", "<Cmd>CxxPreset<CR>", { desc = "ビルドのプリセットを選ぶ" })

-- ビルドしてから、テストを全部動かす。r は run の r（cxxkit.nvim、第34章）
vim.keymap.set("n", "<leader>ra", "<Plug>(CxxTest)", { desc = "テストを全部動かす" })

-- ターミナルモードから、<Esc> を 2 回でノーマルモードに戻る
vim.keymap.set("t", "<Esc><Esc>", [[<C-\><C-n>]], { desc = "ターミナルモードを抜ける" })

-- 画面の下に、PowerShell のターミナルを開く
vim.keymap.set("n", "<leader>tt", function()
  vim.cmd("botright 12split")
  vim.cmd.terminal("powershell -NoLogo")
end, { desc = "下にターミナルを開く" })

-- 取り消しの木を表示する（Neovim 付属のプラグイン）
vim.cmd.packadd("nvim.undotree")
vim.keymap.set("n", "<leader>u", "<Cmd>Undotree<CR>", { desc = "取り消しの木を開く・閉じる" })
```

### lua/my/autocmds.lua

autocmd。（第17章、書き換え：第25章）

```lua
-- autocmd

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

-- ターミナルを開いたら、ターミナルモードに入る
vim.api.nvim_create_autocmd("TermOpen", {
  group = group,
  desc = "ターミナルを開いたらターミナルモードに入る",
  command = "startinsert",
})
```

### lua/my/commands.lua

ユーザーコマンド。（第17章、書き換え：第26章、第40章、第42章、第43章）

```lua
-- ユーザーコマンド

local tools = require("my.tools")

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
  complete = function(arglead, cmdline)
    -- 2 つ目の引数を打っているときだけ、オプションを候補に出す
    local words = vim.split(cmdline, "%s+")
    if #words == 3 and vim.startswith("--header-only", arglead) then
      return { "--header-only" }
    end
    return {}
  end,
})

-- カーソルの下の識別子を数える（第16章）
vim.api.nvim_create_user_command("CountWord", tools.count_word, { desc = "カーソルの下の識別子を数える" })

-- 開発中のプラグインを読み込み直す（例：:Reload cxxkit）
vim.api.nvim_create_user_command("Reload", function(opts)
  local name = opts.args

  -- 1. name と、name. で始まるモジュールを忘れさせる
  for module in pairs(package.loaded) do
    if module == name or vim.startswith(module, name .. ".") then
      package.loaded[module] = nil
    end
  end

  -- 2. 入り口の plugin/name.lua を実行し直す
  vim.g["loaded_" .. name] = nil
  for _, file in ipairs(vim.api.nvim_get_runtime_file("plugin/" .. name .. ".lua", true)) do
    vim.cmd.source(file)
  end

  vim.notify(name .. " を読み込み直しました")
end, { nargs = 1, desc = "開発中のプラグインを読み込み直す" })

-- Lua のコードを 10 回動かして、1 回あたりの時間を知らせる（第40章）
-- 例：:Measure require("cxxkit.funclines").refresh(0)
vim.api.nvim_create_user_command("Measure", function(opts)
  local fn, err = load(opts.args, "=Measure")
  if not fn then
    vim.notify(err, vim.log.levels.ERROR)
    return
  end
  tools.measure(fn)
end, { nargs = "+", complete = "lua", desc = "Lua のコードを動かして、かかる時間を測る" })

-- 今のバッファで多く使われている単語を、textkit の DLL で数えて表示する（第42章）
-- 例：:TopWords 5
vim.api.nvim_create_user_command("TopWords", function(opts)
  local n = tonumber(opts.args) or 10
  if n < 1 or n % 1 ~= 0 then
    vim.notify("数は 1 以上の整数で指定します", vim.log.levels.ERROR)
    return
  end
  local ok, words, total = pcall(require("my.textkit").most_common, 0, n)
  if not ok then
    vim.notify(words, vim.log.levels.ERROR)
    return
  end
  local lines = { ("単語の総数：%d"):format(total) }
  for i, item in ipairs(words) do
    table.insert(lines, ("%2d. %s（%d 回）"):format(i, item.word, item.count))
  end
  vim.notify(table.concat(lines, "\n"))
end, { nargs = "?", desc = "多く使われている単語を、textkit の DLL で数える" })

-- 今のバッファの単語を textkit_push.exe に数えさせ、結果を右のバッファに書き込ませる（第43章）
-- textkit_push.exe は v:servername のアドレスへ msgpack-RPC でつなぎ直して書き込む
-- 例：:TextkitPush 5
vim.api.nvim_create_user_command("TextkitPush", function(opts)
  local exe = vim.fs.joinpath(vim.env.USERPROFILE, "src", "textkit", "build", "release", "textkit_push.exe")
  if vim.fn.executable(exe) == 0 then
    vim.notify("textkit_push.exe がありません：" .. exe, vim.log.levels.ERROR)
    return
  end
  if vim.v.servername == "" then
    vim.notify("この Neovim は RPC のアドレスを持っていません", vim.log.levels.ERROR)
    return
  end
  local n = tonumber(opts.args ~= "" and opts.args or "10")
  if not n or n < 1 or n % 1 ~= 0 then
    vim.notify("数は 1 以上の整数で指定します", vim.log.levels.ERROR)
    return
  end
  vim.system(
    { exe, "--server", vim.v.servername, "-n", tostring(n) },
    { stdin = vim.api.nvim_buf_get_lines(0, 0, -1, false), text = true },
    function(out)
      -- このコールバックは、Neovim がほかの処理をしている途中に呼ばれることがある
      if out.code ~= 0 then
        vim.schedule(function()
          vim.notify(vim.trim(out.stderr), vim.log.levels.ERROR)
        end)
      end
    end
  )
end, { nargs = "?", desc = "今のバッファの単語を textkit_push.exe で数え、結果を書き込ませる" })
```

### lua/my/tools.lua

自分で作った小さな関数。（第17章、書き換え：第40章）

```lua
-- 自分で作った小さな関数をまとめたモジュール
local M = {}

-- カーソルの下の識別子が、今のバッファに何回出てくるかを数える
function M.count_word()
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

-- fn を count 回呼んで、1 回あたりの時間（ミリ秒）を知らせる（第40章）
-- 1 回目は、モジュールの読み込みなどが入って遅くなるので、数えない
---@param fn fun()
---@param count? integer 呼ぶ回数（省くと 10）
function M.measure(fn, count)
  count = count or 10
  fn()
  local start = vim.uv.hrtime() -- ナノ秒
  for _ = 1, count do
    fn()
  end
  local ms = (vim.uv.hrtime() - start) / 1e6 / count
  vim.notify(("1 回あたり %.3f ミリ秒（%d 回の平均）"):format(ms, count))
end

return M
```

## E.6 LSP

### lua/my/lsp.lua

LSP と診断の表示、LspAttach のキーマップ。（第20章、書き換え：第25章、第39章）

```lua
-- LSP（言語サーバー）

-- 診断（エラーや警告）の表示のしかた
vim.diagnostic.config({
  virtual_text = { current_line = true }, -- カーソルのある行だけ、行末にメッセージを出す
  severity_sort = true,                   -- 重いもの（エラー）を優先して表示する
})

-- カーソルが 300 ミリ秒止まったら、current_line の表示を更新する
vim.o.updatetime = 300

-- clangd と lua-language-server を有効にする（設定は lsp/clangd.lua と lsp/lua_ls.lua）
vim.lsp.enable({ "clangd", "lua_ls" })

-- 言語サーバーがバッファにつながったときに、そのバッファ用のキーマップを作る
vim.api.nvim_create_autocmd("LspAttach", {
  group = vim.api.nvim_create_augroup("my.lsp", { clear = true }),
  desc = "LSP 用のキーマップを作る",
  callback = function(ev)
    local client = assert(vim.lsp.get_client_by_id(ev.data.client_id))

    local function map(lhs, rhs, desc)
      vim.keymap.set("n", lhs, rhs, { buf = ev.buf, desc = desc })
    end

    map("gD", vim.lsp.buf.declaration, "宣言へ移動")
    map("<leader>dl", vim.diagnostic.setloclist, "診断を location list に入れる")

    -- インレイヒント（引数名や推論された型の表示）に対応していれば、切り替えるキーを作る
    if client:supports_method("textDocument/inlayHint") then
      map("<leader>ih", function()
        local enabled = vim.lsp.inlay_hint.is_enabled({ bufnr = ev.buf })
        vim.lsp.inlay_hint.enable(not enabled, { bufnr = ev.buf })
      end, "インレイヒントの表示を切り替える")
    end

    -- 整形に対応していれば、保存する直前に整形する
    if client:supports_method("textDocument/formatting") then
      local format_group = vim.api.nvim_create_augroup("my.format", { clear = false })
      -- このバッファの古い登録を消してから作る（言語サーバーがつなぎ直したとき用）
      vim.api.nvim_clear_autocmds({ group = format_group, buf = ev.buf })
      vim.api.nvim_create_autocmd("BufWritePre", {
        group = format_group,
        buf = ev.buf,
        desc = "保存する前に整形する",
        callback = function()
          if vim.g.format_on_save ~= false then
            vim.lsp.buf.format({ bufnr = ev.buf, id = client.id, timeout_ms = 1000 })
          end
        end,
      })
    end
  end,
})

-- 保存時の整形を切り替える（古いコードを少しだけ直したいときなどに止める）
vim.keymap.set("n", "<leader>tf", function()
  vim.g.format_on_save = vim.g.format_on_save == false
  vim.notify("保存時の整形: " .. (vim.g.format_on_save and "オン" or "オフ"))
end, { desc = "保存時の整形を切り替える" })
```

### lsp/clangd.lua

clangd の設定。（第20章）

```lua
-- C/C++ の言語サーバー clangd の設定
return {
  -- 言語サーバーを起動するコマンド
  cmd = { "clangd" },
  -- この言語サーバーを使うファイルタイプ
  filetypes = { "c", "cpp" },
  -- プロジェクトの一番上のフォルダーを見分けるための目印
  root_markers = { ".clangd", ".git", "compile_commands.json" },
}
```

### lsp/lua_ls.lua

lua-language-server の設定。（第39章）

```lua
-- Lua の言語サーバー lua-language-server の設定（第39章）
-- Neovim の API やプラグインの型は、lazydev.nvim が教える（lua/my/plugins/lazydev.lua）
return {
  -- 言語サーバーを起動するコマンド
  cmd = { "lua-language-server" },
  -- この言語サーバーを使うファイルタイプ
  filetypes = { "lua" },
  -- プロジェクトの一番上のフォルダーを見分けるための目印
  root_markers = { ".luarc.json", ".git" },
  settings = {
    Lua = {
      -- lua-language-server の整形を使わない。保存のたびに、本書の書き方と違う形に書き換わることがあるため
      format = { enable = false },
    },
  },
}
```

## E.7 lazy.nvim とプラグイン

### lua/my/lazy.lua

lazy.nvim の準備と読み込み。（第18章、書き換え：第41章）

```lua
-- lazy.nvim の準備と読み込み

-- lazy.nvim を置く場所（~\AppData\Local\nvim-data\lazy\lazy.nvim）
local lazypath = vim.fn.stdpath("data") .. "/lazy/lazy.nvim"

-- まだ無ければ、GitHub から取ってくる
if not vim.uv.fs_stat(lazypath) then
  local lazyrepo = "https://github.com/folke/lazy.nvim.git"
  local out = vim.fn.system({ "git", "clone", "--filter=blob:none", "--branch=stable", lazyrepo, lazypath })
  if vim.v.shell_error ~= 0 then
    vim.api.nvim_echo({
      { "Failed to clone lazy.nvim:\n", "ErrorMsg" },
      { out, "WarningMsg" },
      { "\nPress any key to exit..." },
    }, true, {})
    vim.fn.getchar()
    os.exit(1)
  end
end

-- lazy.nvim のフォルダーを runtimepath の先頭に加える
vim.opt.rtp:prepend(lazypath)

require("lazy").setup({
  -- プラグインの設定は lua/my/plugins/ の下のファイルから読み込む
  spec = {
    { import = "my.plugins" },
  },
  -- 起動時にインストールが始まったとき、画面に使うカラースキーム
  install = { colorscheme = { "habamax" } },
  -- 本書のプラグインは luarocks を使わないので、その仕組みを切る
  rocks = { enabled = false },
  -- dev = true を書いたプラグインは、GitHub から取ってこずに、このフォルダーの中の同じ名前のフォルダーを使う（第41章）
  dev = {
    path = vim.fs.joinpath(vim.env.USERPROFILE, "src"),
  },
})
```

### lua/my/plugins/colorscheme.lua

カラースキーム。（第18章）

```lua
-- カラースキーム
return {
  {
    "folke/tokyonight.nvim",
    lazy = false,      -- 起動時に読み込む
    priority = 1000,   -- ほかのプラグインより先に読み込む
    opts = {
      style = "moon",  -- storm、moon、night、day の 4 種類から選ぶ
    },
    config = function(_, opts)
      require("tokyonight").setup(opts)
      vim.cmd.colorscheme("tokyonight")
    end,
  },
}
```

### lua/my/plugins/ui.lua

ステータスラインなどの見た目。（第18章）

```lua
-- 画面の見た目に関わるプラグイン
return {
  {
    "nvim-lualine/lualine.nvim",
    dependencies = { "nvim-tree/nvim-web-devicons" },
    event = "VeryLazy",   -- 起動が終わってから読み込む
    opts = {
      options = {
        theme = "auto",   -- 今のカラースキームに合わせた配色にする
      },
      sections = {
        -- 中央の左寄せの部分に、作業フォルダーからの相対パスを表示する
        lualine_c = { { "filename", path = 1 } },
      },
    },
  },
}
```

### lua/my/plugins/treesitter.lua

Tree-sitter。（第19章）

```lua
-- Tree-sitter
return {
  {
    "nvim-treesitter/nvim-treesitter",
    branch = "main",
    lazy = false,            -- nvim-treesitter は遅延読み込みに対応していない
    build = ":TSUpdate",     -- プラグインを更新したら、パーサーも更新する
    config = function()
      -- C++ のパーサーを入れる（入っていれば何もしない）
      require("nvim-treesitter").install({ "cpp" })
    end,
  },
  {
    "nvim-treesitter/nvim-treesitter-textobjects",
    branch = "main",
    config = function()
      require("nvim-treesitter-textobjects").setup({
        select = {
          lookahead = true,   -- カーソルの先にある対象も選べるようにする
          -- 関数全体とクラス全体は、行単位で選択する
          selection_modes = {
            ["@function.outer"] = "V",
            ["@class.outer"] = "V",
          },
        },
        move = {
          set_jumps = true,   -- 移動の前の位置をジャンプリストに残す
        },
      })

      local select = require("nvim-treesitter-textobjects.select")
      local move = require("nvim-treesitter-textobjects.move")

      -- テキストオブジェクト（ビジュアルモードとオペレーター待ちモード）
      local objects = {
        { "af", "@function.outer", "関数全体" },
        { "if", "@function.inner", "関数の本体の中" },
        { "ac", "@class.outer", "クラス全体" },
        { "ic", "@class.inner", "クラスの本体" },
        { "aa", "@parameter.outer", "引数（区切りのカンマを含む）" },
        { "ia", "@parameter.inner", "引数" },
      }
      for _, o in ipairs(objects) do
        local lhs, query, desc = o[1], o[2], o[3]
        vim.keymap.set({ "x", "o" }, lhs, function()
          select.select_textobject(query, "textobjects")
        end, { desc = desc })
      end

      -- 関数の単位で移動する
      vim.keymap.set({ "n", "x", "o" }, "]m", function()
        move.goto_next_start("@function.outer", "textobjects")
      end, { desc = "次の関数の先頭へ" })
      vim.keymap.set({ "n", "x", "o" }, "[m", function()
        move.goto_previous_start("@function.outer", "textobjects")
      end, { desc = "前の関数の先頭へ" })
      vim.keymap.set({ "n", "x", "o" }, "]M", function()
        move.goto_next_end("@function.outer", "textobjects")
      end, { desc = "次の関数の末尾へ" })
      vim.keymap.set({ "n", "x", "o" }, "[M", function()
        move.goto_previous_end("@function.outer", "textobjects")
      end, { desc = "前の関数の末尾へ" })
    end,
  },
}
```

### lua/my/plugins/completion.lua

補完（blink.cmp）。（第21章）

```lua
-- 補完
return {
  {
    "saghen/blink.cmp",
    -- 1.x の安定版を使う。リリースのタグから、作り済みの高速な部品がダウンロードされる
    version = "1.*",
    dependencies = { "rafamadriz/friendly-snippets" },
    opts = {
      -- キーの割り当て。default は組み込みの補完と同じく <C-y> で確定する
      keymap = { preset = "default" },
      appearance = {
        nerd_font_variant = "mono",
      },
      completion = {
        -- 候補を選んでから 0.5 秒たつと、説明を自動で表示する
        documentation = { auto_show = true, auto_show_delay_ms = 500 },
      },
      sources = {
        default = { "lsp", "path", "snippets", "buffer" },
      },
      fuzzy = { implementation = "prefer_rust_with_warning" },
    },
  },
}
```

### lua/my/plugins/telescope.lua

ファジーファインダー（telescope.nvim）。（第22章）

```lua
-- ファジーファインダー
local function builtin(name, opts)
  return function()
    require("telescope.builtin")[name](opts)
  end
end

return {
  {
    "nvim-telescope/telescope.nvim",
    version = "*",
    dependencies = {
      "nvim-lua/plenary.nvim",
      "nvim-tree/nvim-web-devicons",
      {
        "nvim-telescope/telescope-fzf-native.nvim",
        build = "cmake -S. -Bbuild -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release --target install",
      },
    },
    -- :Telescope コマンドか、次のキーのどれかを使ったときに読み込む
    cmd = "Telescope",
    keys = {
      { "<leader>ff", builtin("find_files"), desc = "ファイルを探す" },
      { "<leader>fg", builtin("live_grep"), desc = "文字列を探す" },
      { "<leader>fw", builtin("grep_string"), desc = "カーソルの下の単語を探す" },
      { "<leader>fb", builtin("buffers"), desc = "バッファを選ぶ" },
      { "<leader>fo", builtin("oldfiles"), desc = "最近開いたファイル" },
      { "<leader>fs", builtin("lsp_document_symbols"), desc = "ファイルの中のシンボル" },
      { "<leader>fS", builtin("lsp_dynamic_workspace_symbols"), desc = "プロジェクトのシンボル" },
      { "<leader>fd", builtin("diagnostics"), desc = "診断の一覧" },
      { "<leader>fh", builtin("help_tags"), desc = "ヘルプを探す" },
      { "<leader>fr", builtin("resume"), desc = "前回の検索に戻る" },
      { "<leader>fc", builtin("find_files", { cwd = vim.fn.stdpath("config") }), desc = "設定ファイルを探す" },
    },
    opts = {
      defaults = {
        -- ファイル名を先に、フォルダーをあとに表示する
        path_display = { "filename_first" },
      },
    },
    config = function(_, opts)
      local telescope = require("telescope")
      telescope.setup(opts)
      -- fzf-native のビルドに失敗していても、telescope は使えるようにする
      pcall(telescope.load_extension, "fzf")
    end,
  },
}
```

### lua/my/plugins/dap.lua

デバッガー（nvim-dap、codelldb）。（第24章）

```lua
-- デバッガー（nvim-dap と nvim-dap-ui、第24章）
local function dap(name)
  return function()
    require("dap")[name]()
  end
end

return {
  {
    "mfussenegger/nvim-dap",
    dependencies = {
      "rcarriga/nvim-dap-ui",
      "nvim-neotest/nvim-nio",
    },
    -- 次のキーのどれかを使ったときに読み込む
    keys = {
      { "<F5>", dap("continue"), desc = "デバッグを始める・続ける" },
      { "<F9>", dap("toggle_breakpoint"), desc = "ブレークポイントを置く・外す" },
      { "<F10>", dap("step_over"), desc = "次の行へ進む" },
      { "<leader>dc", dap("continue"), desc = "デバッグを始める・続ける" },
      { "<leader>db", dap("toggle_breakpoint"), desc = "ブレークポイントを置く・外す" },
      { "<leader>dn", dap("step_over"), desc = "次の行へ進む" },
      { "<leader>di", dap("step_into"), desc = "関数の中へ入る" },
      { "<leader>do", dap("step_out"), desc = "関数から出る" },
      { "<leader>dC", dap("run_to_cursor"), desc = "カーソルの行まで実行する" },
      { "<leader>dq", dap("terminate"), desc = "デバッグを終える" },
      { "<leader>dr", dap("run_last"), desc = "前回と同じ設定でデバッグする" },
      { "<leader>du", function() require("dapui").toggle() end, desc = "デバッグの画面を開く・閉じる" },
      { "<leader>de", function() require("dapui").eval() end, mode = { "n", "x" }, desc = "式の値を見る" },
      { "<leader>dB", function()
        require("dap").toggle_breakpoint(vim.fn.input("条件: "))
      end, desc = "条件付きのブレークポイントを置く" },
      { "<leader>dL", function()
        require("dap").toggle_breakpoint(nil, nil, vim.fn.input("表示する文: "))
      end, desc = "ログポイントを置く" },
    },
    config = function()
      local dap = require("dap")
      local dapui = require("dapui")

      -- デバッグアダプター：codelldb を起動し、標準入出力でやり取りする
      dap.adapters.codelldb = {
        type = "executable",
        command = vim.fs.joinpath(vim.env.LOCALAPPDATA, "codelldb", "extension", "adapter", "codelldb.exe"),
      }

      -- C++ のファイルから使う、デバッグの設定
      dap.configurations.cpp = {
        {
          name = "実行ファイルを選んでデバッグする",
          type = "codelldb",
          request = "launch",
          program = function()
            local path = vim.fn.input({
              prompt = "実行ファイル: ",
              default = vim.fn.getcwd() .. "\\build\\debug\\",
              completion = "file",
            })
            return path ~= "" and path or dap.ABORT
          end,
          cwd = "${workspaceFolder}",
          terminal = "console",
        },
      }

      -- デバッグを始めたら画面を開き、終わったら閉じる
      dapui.setup()
      dap.listeners.before.attach.my_dapui = function() dapui.open() end
      dap.listeners.before.launch.my_dapui = function() dapui.open() end
      dap.listeners.before.event_terminated.my_dapui = function() dapui.close() end
      dap.listeners.before.event_exited.my_dapui = function() dapui.close() end
    end,
  },
}
```

### lua/my/plugins/git.lua

Git（gitsigns.nvim）。（第25章）

```lua
-- Git（gitsigns.nvim）
return {
  {
    "lewis6991/gitsigns.nvim",
    -- ファイルを開いたときに読み込む
    event = { "BufReadPre", "BufNewFile" },
    opts = {
      -- Git で管理されたファイルのバッファにつながったときに、キーマップを作る
      on_attach = function(bufnr)
        local gitsigns = require("gitsigns")

        local function map(mode, lhs, rhs, desc)
          vim.keymap.set(mode, lhs, rhs, { buf = bufnr, desc = desc })
        end

        -- 変更のまとまり（ハンク）の間を移動する。差分モードでは本来の ]c と [c
        map("n", "]c", function()
          if vim.wo.diff then
            vim.cmd.normal({ "]c", bang = true })
          else
            gitsigns.nav_hunk("next")
          end
        end, "次の変更へ")
        map("n", "[c", function()
          if vim.wo.diff then
            vim.cmd.normal({ "[c", bang = true })
          else
            gitsigns.nav_hunk("prev")
          end
        end, "前の変更へ")

        -- ハンクを確かめる、ステージする、取り消す
        map("n", "<leader>hp", gitsigns.preview_hunk, "変更を小さなウィンドウで見る")
        map("n", "<leader>hi", gitsigns.preview_hunk_inline, "変更をその場で見る")
        map("n", "<leader>hs", gitsigns.stage_hunk, "変更をステージする・戻す")
        map("n", "<leader>hr", gitsigns.reset_hunk, "変更を取り消す")
        map("x", "<leader>hs", function()
          gitsigns.stage_hunk({ vim.fn.line("."), vim.fn.line("v") })
        end, "選んだ行の変更をステージする")
        map("x", "<leader>hr", function()
          gitsigns.reset_hunk({ vim.fn.line("."), vim.fn.line("v") })
        end, "選んだ行の変更を取り消す")

        -- 誰がいつ書いた行か、差分、一覧
        map("n", "<leader>hb", function()
          gitsigns.blame_line({ full = true })
        end, "この行を書いたコミットを見る")
        map("n", "<leader>hd", gitsigns.diffthis, "差分モードで比べる")
        map("n", "<leader>hq", gitsigns.setqflist, "変更を quickfix リストに入れる")
        map("n", "<leader>tb", gitsigns.toggle_current_line_blame, "行の作者の表示を切り替える")

        -- ih：ハンクを選ぶテキストオブジェクト（dih、yih、vih など）
        map({ "o", "x" }, "ih", gitsigns.select_hunk, "ハンク")
      end,
    },
  },
}
```

### lua/my/plugins/cxxkit.lua

自作の cxxkit.nvim。（第26章、書き換え：第35章、第39章、第41章）

```lua
-- 自作の cxxkit.nvim（第41章から GitHub に公開したもの）
return {
  {
    -- <ユーザー名> は、自分の GitHub のユーザー名に変える
    "<ユーザー名>/cxxkit.nvim",
    -- 1.x.x の中で、いちばん新しい版を使う。2.0.0 には上げない
    version = "^1.0.0",
    -- 開発のあいだは、GitHub から取ってこずに、手元のフォルダー（lazy.lua の dev.path）を使う。
    -- 公開した版を試すときは、false にして :Lazy sync する
    dev = true,
    main = "cxxkit",
    -- setup() に渡す設定。書かなかった項目は既定の設定のまま
    -- 型の注釈（第39章）を付けておくと、項目の名前が補完され、書き間違いに警告が出る
    ---@type cxxkit.Options
    opts = {
      -- 保存のたびに clang-tidy で調べる（第35章）。重く感じたら false にする
      tidy = { on_save = true },
    },
  },
}
```

### lua/my/plugins/minitest.lua

プラグインのテストを Neovim の中から動かす。（第38章）

```lua
-- プラグインのテストを、Neovim の中から動かす（第38章）
-- テストは cxxkit.nvim のフォルダーを今のフォルダーにして動かす（:cd で移ってから使う）
return {
  {
    "nvim-mini/mini.test",
    main = "mini.test",
    version = "*",
    -- opts を書くと、読み込んだときに require("mini.test").setup(opts) が呼ばれる
    opts = {},
    keys = {
      {
        "<leader>Tf",
        function()
          require("mini.test").run_file()
        end,
        desc = "このファイルのテストを動かす",
      },
      {
        "<leader>Tn",
        function()
          require("mini.test").run_at_location()
        end,
        desc = "カーソルのあるテストを動かす",
      },
    },
  },
}
```

### lua/my/plugins/lazydev.lua

lua-language-server に Neovim の API を教える。（第39章）

```lua
-- Lua のファイルを書くときに、lua-language-server に Neovim の API とプラグインの型を教える（第39章）
return {
  {
    "folke/lazydev.nvim",
    ft = "lua", -- Lua のファイルを開いたときに読み込む
    opts = {
      library = {
        -- 「cxxkit」と書いたファイルでは、自作の cxxkit.nvim の型を読む（---@type cxxkit.Options など）
        { path = "cxxkit.nvim", words = { "cxxkit" } },
        -- 「MiniTest」と書いたファイル（cxxkit.nvim のテスト）では、mini.test の型を読む
        { path = "mini.test", words = { "MiniTest" } },
      },
    },
  },
}
```

## E.8 ファイルの種類ごとの設定とビルド

### after/ftplugin/cpp.lua

C++ のファイルだけの設定とキーマップ。（第12章、書き換え：第14章、第19章、第23章、第27章、第29章、第34章、第35章、第36章、第37章）

```lua
-- C++ のファイルでは、o や O でコメントの記号を自動で入れない
vim.opt_local.formatoptions:remove("o")

-- インデントの規則を textkit のスタイルに合わせる
--   N-s : namespace の中を字下げしない
--   g0  : public: などを class の行と同じ位置に置く
--   :0  : case を switch の行と同じ位置に置く
--   (0  : 閉じていない ( の続きの行を、( の次の文字にそろえる
vim.opt_local.cinoptions = "N-s,g0,:0,(0"

-- Tree-sitter で色分けし、構文木をもとに折りたたむ
-- （C++ のパーサーがまだ入っていなければ、何もしない）
if pcall(vim.treesitter.start) then
  vim.opt_local.foldmethod = "expr"
  vim.opt_local.foldexpr = "v:lua.vim.treesitter.foldexpr()"
end

-- :make で CMake のビルドをする（compiler/cmake.lua、第23章）
vim.cmd.compiler("cmake")

-- ヘッダーとソースを切り替える（cxxkit.nvim、第27章）
vim.keymap.set("n", "<leader>o", "<Plug>(CxxSwitch)", { buf = 0, desc = "ヘッダーとソースを切り替える" })

-- 関数ごとの行数の表示を切り替える（cxxkit.nvim、第29章）
vim.keymap.set("n", "<leader>tl", "<Plug>(CxxFuncLines)", { buf = 0, desc = "関数の行数の表示を切り替える" })

-- カーソルのあるテストだけを動かす（cxxkit.nvim、第34章）
vim.keymap.set("n", "<leader>rn", "<Plug>(CxxTestNearest)", { buf = 0, desc = "カーソルのあるテストを動かす" })

-- clang-tidy で調べる（cxxkit.nvim、第35章）
vim.keymap.set("n", "<leader>ct", "<Plug>(CxxTidy)", { buf = 0, desc = "clang-tidy で調べる" })

-- clangd に AST を尋ねて表示する（cxxkit.nvim、第36章）。ビジュアルモードでは選んだ行の AST
vim.keymap.set({ "n", "x" }, "<leader>ca", "<Plug>(CxxAst)", { buf = 0, desc = "AST を表示する" })

-- 関数の宣言から、ソースに定義の雛形を作る（cxxkit.nvim、第37章）
vim.keymap.set("n", "<leader>cd", "<Plug>(CxxDefine)", { buf = 0, desc = "定義の雛形を作る" })
```

### after/ftplugin/lua.lua

Lua のファイルだけの設定（字下げを 2 文字にする）。（第14章）

```lua
-- Lua のファイルは 2 文字で字下げする（本書の Lua のコードに合わせる）
vim.opt_local.shiftwidth = 2
vim.opt_local.tabstop = 2
```

### compiler/cmake.lua

`:compiler cmake` の設定。（第23章）

```lua
-- :compiler cmake で読み込まれる設定（第23章）
-- CMake のビルドのプリセットでビルドし、MSVC と clang-cl のエラーを読み取る
vim.g.current_compiler = "cmake"

-- :make で実行するコマンド
vim.cmd([[CompilerSet makeprg=cmake\ --build\ --preset\ debug]])

-- clang-cl のエラー:  C:\...\word_counter.cpp(41,12): error: use of undeclared identifier ...
vim.cmd([[CompilerSet errorformat=%f(%l\\,%c):\ %trror:\ %m,%f(%l\\,%c):\ %tarning:\ %m]])
-- MSVC のエラー:      C:\...\word_counter.cpp(41): error C2065: 'word_totl_': ...
vim.cmd([[CompilerSet errorformat+=%f(%l):\ %t%*\\D%n:\ %m,%f(%l\\,%c):\ %t%*\\D%n:\ %m]])

-- ビルドの出力を、Windows の既定の文字コードとして読む（日本語の MSVC のメッセージ）
vim.cmd([[CompilerSet makeencoding=char]])
```

### snippets/cpp.json

C++ のスニペット。（第21章）

```json
{
  "range-based for": {
    "prefix": "rfor",
    "body": [
      "for (const auto& ${1:item} : ${2:items}) {",
      "\t$0",
      "}"
    ],
    "description": "範囲 for 文（要素を const 参照で受け取る）"
  },
  "textkit class": {
    "prefix": "tkclass",
    "body": [
      "// ${2:このクラスの説明}",
      "class ${1:name} {",
      "public:",
      "\texplicit $1(${3});",
      "\t$0",
      "",
      "private:",
      "};"
    ],
    "description": "textkit の書き方のクラス定義"
  }
}
```

## E.9 C++ と Lua をつなぐ

### lua/my/textkit.lua

textkit の DLL を LuaJIT の FFI で呼ぶ。（第42章）

```lua
-- textkit の DLL（textkit_c.dll）を、LuaJIT の FFI で呼ぶ（第42章）
local M = {}

local ffi = require("ffi")

-- textkit_c.h の宣言を、C の書き方のまま LuaJIT に教える。
-- 同じ型を 2 回宣言するとエラーになるので、:Reload で読み込み直したときは飛ばす
if not pcall(ffi.typeof, "textkit_entry") then
  ffi.cdef([[
    typedef struct textkit_counter textkit_counter;
    typedef struct textkit_entry {
      const char* word;
      size_t len;
      size_t count;
    } textkit_entry;

    textkit_counter* textkit_counter_new(void);
    void textkit_counter_free(textkit_counter* counter);
    int textkit_counter_add(textkit_counter* counter, const char* text, size_t len);
    size_t textkit_counter_count(const textkit_counter* counter, const char* word, size_t len);
    size_t textkit_counter_total(const textkit_counter* counter);
    size_t textkit_counter_most_common(textkit_counter* counter, size_t n, textkit_entry* out);
  ]])
end

-- textkit をビルドしてできる DLL の場所
local function dll_path()
  return vim.fs.joinpath(vim.env.USERPROFILE, "src", "textkit", "build", "release", "textkit_c.dll")
end

-- 読み込んだ DLL。1 度読み込んだら、Neovim を終わるまで使う
local lib

-- DLL を読み込む。
-- ビルドしてできた DLL をそのまま読み込むと、Windows がそのファイルを使用中にして、
-- 次のビルドで上書きできなくなる。そこで、写しを作って、写しのほうを読み込む
local function load()
  if lib then
    return lib
  end
  local src = dll_path()
  local stat = vim.uv.fs_stat(src)
  if not stat then
    error(("textkit_c.dll がありません。textkit を release でビルドしてください: %s"):format(src), 0)
  end
  local dir = vim.fs.joinpath(vim.fn.stdpath("cache"), "textkit")
  vim.fn.mkdir(dir, "p")
  -- ビルドした時刻を名前に入れる。ビルドし直したら、別の写しになる
  local copy = vim.fs.joinpath(dir, ("textkit_c-%d.dll"):format(stat.mtime.sec))
  if not vim.uv.fs_stat(copy) then
    assert(vim.uv.fs_copyfile(src, copy))
  end
  lib = ffi.load(copy)
  return lib
end

-- 新しい textkit_counter を作る。Lua から使われなくなったら、textkit_counter_free() で消す
local function new_counter()
  local textkit = load()
  local counter = textkit.textkit_counter_new()
  if counter == nil then
    error("textkit_counter を作れませんでした", 0)
  end
  return ffi.gc(counter, textkit.textkit_counter_free)
end

--- バッファの単語を数え、多い順に n 個を返す
---@param buf integer バッファ番号（0 は今のバッファ）
---@param n integer
---@return { word: string, count: integer }[] words
---@return integer total 単語の総数
function M.most_common(buf, n)
  local textkit = load()
  local counter = new_counter()
  for _, line in ipairs(vim.api.nvim_buf_get_lines(buf, 0, -1, false)) do
    if textkit.textkit_counter_add(counter, line, #line) ~= 0 then
      error("textkit_counter_add が失敗しました", 0)
    end
  end

  local out = ffi.new("textkit_entry[?]", n)
  local got = tonumber(textkit.textkit_counter_most_common(counter, n, out))
  local words = {}
  for i = 0, got - 1 do
    -- word は counter の中の文字列を指している。counter が消える前に、Lua の文字列に写す
    table.insert(words, {
      word = ffi.string(out[i].word, tonumber(out[i].len)),
      count = tonumber(out[i].count),
    })
  end
  return words, tonumber(textkit.textkit_counter_total(counter))
end

return M
```

## E.10 道具

### scripts/startuptime.lua

起動時間のログをまとめるスクリプト。（第40章）

```lua
-- nvim --startuptime のログをまとめて、起動の時間と、時間のかかったものを表示する（第40章）
-- 使い方：nvim -l scripts/startuptime.lua {ログのファイル} [表示する数]

local path = arg[1]
if not path then
  error("使い方：nvim -l scripts/startuptime.lua {ログのファイル} [表示する数]", 0)
end
local count = tonumber(arg[2]) or 15

-- ログを、起動 1 回ぶんの記録に分ける
-- 画面のある Neovim では、1 回の起動で、画面の側（Primary）と本体（Embedded）の 2 つの記録が書かれる
local runs = {}
local run = nil
for line in io.lines(path) do
  local process = line:match("^%-%-%- Startup times for process: (.+) %-%-%-$")
  if process then
    run = { process = process, total = nil, items = {} }
    table.insert(runs, run)
  elseif run then
    -- 3 つの数の行：起動からの時間、中で読んだものを含めた時間、それ自身の時間（self）と、名前
    local self_ms, name = line:match("^%d+%.%d+%s+%d+%.%d+%s+(%d+%.%d+): (.+)$")
    if self_ms then
      table.insert(run.items, { name = name, ms = tonumber(self_ms) })
    else
      -- 最後の行の、起動からの時間が、起動にかかった時間
      local clock = line:match("^(%d+%.%d+)%s+%d+%.%d+: %-%-%- NVIM STARTED %-%-%-")
      if clock then
        run.total = tonumber(clock)
      end
    end
  end
end

-- 設定を読むのは本体（Embedded）。--headless で起動したときなど、本体の記録が無ければ、あるものを使う
local has_embedded = vim.iter(runs):any(function(r)
  return r.process == "Embedded"
end)
local picked = vim.iter(runs)
  :filter(function(r)
    return r.total ~= nil and (r.process == "Embedded" or not has_embedded)
  end)
  :totable()
if #picked == 0 then
  error("起動の記録が見つかりません：" .. path, 0)
end

-- 名前ごとに self の時間を足し、起動の回数で割って平均にする
local total = 0
local sums = {}
for _, r in ipairs(picked) do
  total = total + r.total
  for _, item in ipairs(r.items) do
    sums[item.name] = (sums[item.name] or 0) + item.ms
  end
end
local list = {}
for name, ms in pairs(sums) do
  table.insert(list, { name = name, ms = ms / #picked })
end
table.sort(list, function(a, b)
  return a.ms > b.ms
end)

print(("起動 %d 回の平均：%.1f ミリ秒（%s）"):format(#picked, total / #picked, picked[1].process))
print("それ自身の時間（self）が長いもの：")
for i = 1, math.min(count, #list) do
  print(("%8.2f  %s"):format(list[i].ms, list[i].name))
end
```

## 参照した情報源

- 本書のサンプル `samples/nvim-config/ch43`（この付録のファイルはすべてここから写したもの）
- 各ファイルの説明と参照した資料は、表の「書いた章」「書き換えた章」の各章の本文と「参照した情報源」を見てください
- `:help base-directories`（設定のフォルダーの場所）、`:help lua-guide-config`
