# 第25章 Git・ターミナル・フォーマッター

> **この章のねらい**：textkit を Git で管理し、gitsigns.nvim で変更した行を記号で見ながら、変更のまとまりごとに確かめたり、取り消したり、ステージしたりできるようにします。差分モードで 2 つの版を並べて比べ、組み込みのターミナルを使いこなし、保存のたびに clang-format で整形するようにします。最後に、取り消しの木を画面に表示する `:Undotree` を使います。

第4部の最後の章です。この章を終えると、編集、補完、ビルド、デバッグ、Git、整形と、C++ の開発に必要なことがひととおり Neovim の中でできるようになります。

## 25.1 textkit を Git で管理する

第18章では、Neovim の設定フォルダーを Git で管理しました。textkit も Git で管理しましょう。まず、Git に記録しないファイルを `.gitignore` に書きます。textkit のフォルダーに `.gitignore` を次の内容で作ってください。

```
build/
.cache/
tags
```

`build/` はビルドの結果（第23章）、`.cache/` は clangd の索引（第20章）、`tags` は第11章の ctags のファイルです。どれも、ソースから作り直せるものです。第14章で作った `.ignore` と同じ中身ですが、`.ignore` は ripgrep などの検索の道具が読むファイル、`.gitignore` は Git が読むファイルです（ripgrep は `.gitignore` も読みます）。

Developer PowerShell で、最初のコミットをします。

```powershell
cd $env:USERPROFILE\src\textkit
git init
git add .
git commit -m "第24章までの textkit"
```

`git status` で `nothing to commit, working tree clean` と表示されれば準備完了です。`build` などが `Untracked files` に出ていたら、`.gitignore` を確かめてください。

## 25.2 gitsigns.nvim：変更を記号で見る

Visual Studio のエディターでは、変更した行の左に色の付いた帯が表示されます。**gitsigns.nvim** は、同じことを Neovim で行うプラグインです。行番号の左の記号の列（第14章の `signcolumn`）に、追加、変更、削除を記号で表示します。

### 入れる

`lua\my\plugins\git.lua` を次の内容で作ってください。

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

`:restart` すると、lazy.nvim が gitsigns.nvim を入れます。gitsigns.nvim の README には「設定は不要」とあり、`opts` を書かなくても記号は表示されます。ここでは、`on_attach` でキーマップを作りました。

- **`on_attach`**：gitsigns.nvim が、Git で管理されたファイルのバッファにつながったときに呼ぶ関数です。第20章の `LspAttach` と同じ考え方で、そのバッファだけのキーマップ（`buf = bufnr`）を作ります。Git で管理していないファイルには、これらのキーは作られません。
- **`]c` と `[c`**：本来は、25.3 節の差分モードで「次の変更、前の変更」へ移動するキーです。`vim.wo.diff`（今のウィンドウが差分モードか）を見て、差分モードなら本来の動き、そうでなければ gitsigns.nvim のハンクの移動をします。`vim.cmd.normal({ "]c", bang = true })` は `:normal! ]c` のことで、`!` が付いているので、このキーマップ自身ではなく、本来の `]c` が実行されます。第19章の練習問題 5 で考えた問題の、1 つの答えです。
- **`x` モードの `<leader>hs`**：ビジュアルモードで選んだ行だけをステージします。`vim.fn.line("v")` は、ビジュアルモードで選び始めた行です。

### 使ってみる

`src\word_counter.cpp` を開き、`count` 関数を次のように変えてみてください。`const auto it` の行の上にコメントを 1 行加え、`return` の行を、意味は同じで書き方の違う形に変えます。保存しなくても、少し待つと記号が表示されます。

```
  35 std::size_t word_counter::count(std::string_view word) const
  36 {
┃ 37     // 見つからなければ 0 を返す                          ← 追加した行（緑の ┃）
  38     const auto it = word_counts_.find(word);
┃ 39     return it != word_counts_.end() ? it->second : 0;   ← 変えた行（青などの ┃）
```

（色はカラースキームによって違います。）

| 記号 | 意味 |
|---|---|
| `┃`（緑） | 追加した行 |
| `┃`（青など） | 変更した行 |
| `▁` | この行の下で、行が削除された |
| `▔` | ファイルの先頭の行が削除された |
| `~` | 変更して、その下を削除した |

続けて、次の操作を試してください。

1. `gg` でファイルの先頭に戻り、`]c` を押します。最初の変更のまとまり（**ハンク**）へ移動します。もう一度 `]c` で次のハンクへ移ります。
2. `<leader>hp` を押すと、そのハンクの変更前と変更後が小さなウィンドウに表示されます。`<leader>hi` は、変更前の行をその場に重ねて表示します。
3. 変えた行のハンクで `<leader>hr` を押すと、その変更だけが取り消され、記号が消えます。
4. 追加した行のハンクで `<leader>hs` を押すと、そのハンクが**ステージ**（次のコミットに含める印を付けること）されます。記号の色が変わります。`git status` で見ると、`word_counter.cpp` が「ステージ済み」と「未ステージ」の両方に出ることがあります。ファイルの一部だけをステージしたからです。
5. どこかの行で `<leader>hb` を押すと、その行を最後に変えたコミットの作者、日時、メッセージが表示されます。

ステージした変更をコミットするのは、25.4 節のターミナルで `git commit` を使うか、いったん Neovim の外で行ってください。ステージを取り消すには、ステージしたハンクの上でもう一度 `<leader>hs` を押します。

> **記号の列が混み合うとき**
> 記号の列には、第20章の診断の記号（`E`、`W` など）、第24章のブレークポイントの `B`、gitsigns.nvim の記号が表示されます。`signcolumn` が `"yes"` だと、1 つの行に表示される記号は 1 つだけで、優先度の高いものが選ばれます。両方を並べて見たいときは、`lua\my\options.lua` の設定を `vim.o.signcolumn = "yes:2"`（記号を 2 つまで表示する）に変えてみてください。

### quickfix リストとの連携

`<leader>hq` を押すと、今のファイルの変更が quickfix リストに入り、ウィンドウが開きます。第10章の `]q`、`[q` で変更の間を移動できます。プロジェクト全体の変更を入れるには `:Gitsigns setqflist all` を実行します。コミットの前に、変えたところをひととおり見直すときに便利です。

## 25.3 差分モード

Neovim には、2 つのファイルを左右に並べ、違いを色で示す**差分モード**（diff mode）が組み込まれています。

### Git の版と比べる

`<leader>hd`（`:Gitsigns diffthis`）を押すと、ステージした内容（まだステージしていなければ最後のコミット）を表示するウィンドウが開き、今のバッファと並んで差分モードになります。

| キー・コマンド | 働き |
|---|---|
| `]c` / `[c` | 次の変更、前の変更へ |
| `do` | もう一方のウィンドウの内容を、こちらに取り込む（diff obtain） |
| `dp` | こちらの内容を、もう一方のウィンドウに送る（diff put） |
| `:diffupdate` | 差分を計算し直す |
| `:diffoff` | 今のウィンドウの差分モードを終える（`:diffoff!` ですべてのウィンドウ） |

`]c` は、25.2 節のキーマップのおかげで、差分モードでは本来の「次の変更へ」として働きます。0.13 では `do` と `dp` を `.` で繰り返せるので、`]c` で次の変更へ移って `.` を押せば、同じ向きに続けて取り込めます。

新しく開いたウィンドウは、Git の**インデックス**（ステージした内容を置いておく場所）の版です。このバッファは編集でき、`:w` で保存すると、その内容がインデックスに書き込まれます。つまり、インデックスの版のウィンドウで `do` を押して今の変更を取り込み、`:w` すると、その変更をステージしたことになります。比べ終わったら、インデックスの版のウィンドウを `:q` で閉じてください。

### 2 つのファイルを比べる

Git と関係なく、2 つのファイルを比べることもできます。今のファイルを開いた状態で、比べたいファイルを指定して `:diffsplit` を実行します。

```vim
:diffsplit include\textkit\word_counter.h
```

例として、ヘッダーとソースのように内容の違うファイルを比べても意味はありませんが、「コピーして少し変えたファイル」や「別のブランチから取り出したファイル」を比べるときに使います。すでに 2 つのウィンドウにファイルを開いているなら、それぞれのウィンドウで `:diffthis` を実行しても差分モードになります。

Neovim を差分モードで起動するには、`nvim -d ファイル1 ファイル2` と打ちます。

## 25.4 ターミナルを使いこなす

第23章では、`:terminal` でビルドやプログラムの実行をしました。ここでは、ターミナルの操作をもう少し詳しく見て、使いやすくする設定をします。

### ターミナルのバッファとモード

`:terminal` で開いたターミナルは、Neovim のバッファの 1 つです。普通のバッファと同じように、ウィンドウを分けて並べたり、`:ls` で一覧したり、`:b` で切り替えたりできます。

ターミナルのバッファには、2 つの状態があります。

| 状態 | 入り方 | できること |
|---|---|---|
| **ターミナルモード** | `i`、`a` など | 打ったキーが、ターミナルの中のプログラム（シェルなど）に送られる |
| **ノーマルモード** | `<C-\><C-n>` | 普通のバッファと同じように、移動、検索、ヤンクができる。ターミナルの出力は変更できない |

ノーマルモードでは、`/` でビルドの出力を検索したり、`y` でエラーの行をコピーしたり、`<C-w>` でほかのウィンドウへ移ったりできます。ターミナルモードで `<C-\><C-o>` を押すと、ノーマルモードのコマンドを 1 つだけ実行して、ターミナルモードに戻ります。

> **ターミナルの出力からファイルを開く**
> GoogleTest のテストが失敗したときの `C:\...\word_counter_test.cpp(37): error: ...` のような行で、ノーマルモードにしてファイル名の上にカーソルを置き、`gF` を押すと、そのファイルの 37 行目が開きます。`gF` は、第11章の `gf` に「ファイル名の後ろの行番号へ移動する」ことを加えたコマンドです。

### 使いやすくする

`<C-\><C-n>` は押しにくいので、キーマップを作ります。また、下にターミナルを開くキーも作りましょう。`lua\my\keymaps.lua` に次を加えてください。

```lua
-- ターミナルモードから、<Esc> を 2 回でノーマルモードに戻る
vim.keymap.set("t", "<Esc><Esc>", [[<C-\><C-n>]], { desc = "ターミナルモードを抜ける" })

-- 画面の下に、PowerShell のターミナルを開く
vim.keymap.set("n", "<leader>tt", function()
  vim.cmd("botright 12split")
  vim.cmd.terminal("powershell -NoLogo")
end, { desc = "下にターミナルを開く" })
```

- **`"t"`**：ターミナルモードのキーマップです。`<Esc>` 1 回だけにしなかったのは、シェルやターミナルの中で動くプログラムも `<Esc>` を使うからです（PowerShell では、打ちかけた行を消すのに使います）。`<Esc>` を 1 回だけ押すと、2 回目を待つ少しの時間（`timeoutlen`）のあと、プログラムに送られます。
- **`[[<C-\><C-n>]]`**：Lua の長い文字列を使うと、`\` を `\\` と書かずに済みます。
- **`botright 12split`**：画面のいちばん下に、高さ 12 行のウィンドウを作ります。
- **`powershell -NoLogo`**：`:terminal` に何も指定しないと、`shell` オプションのシェル（Windows では既定で `cmd.exe`）が起動します。ここでは PowerShell を指定しました。`-NoLogo` は、起動時の著作権表示を省きます。Developer PowerShell から起動した Neovim なら、このターミナルでも `cmake` や `cl` がそのまま使えます。

> `shell` オプションを PowerShell に変えることもできますが、その場合は `:make` や `:!` の動きにかかわる `shellcmdflag`、`shellpipe` などもいっしょに変える必要があります（`:help shell-powershell`）。本書では `shell` は既定の `cmd.exe` のままにして、ターミナルを開くときだけ PowerShell を指定します。

さらに、ターミナルを開いたらすぐに打てるように、`lua\my\autocmds.lua` に autocmd を加えます。第15章で作ったグループ `group` を使います。

```lua
-- ターミナルを開いたら、ターミナルモードに入る
vim.api.nvim_create_autocmd("TermOpen", {
  group = group,
  desc = "ターミナルを開いたらターミナルモードに入る",
  command = "startinsert",
})
```

`:restart` して `<leader>tt` を押すと、下に PowerShell が開き、すぐにコマンドを打てます。`git status` や `git commit -m "..."` を打ってみてください。`<Esc><Esc>` でノーマルモードに戻り、`<C-k>`（第14章のキーマップ）で上のウィンドウへ移れます。ターミナルのウィンドウに戻って `i` を押せば、続きを打てます。

PowerShell を `exit` で終えると、ターミナルに `[Process exited]` と表示されます。`:terminal` を引数なしで開いた（`shell` のシェルを使った）ときは、エラーなしで終わるとバッファが自動で閉じますが（Neovim の既定の autocmd）、ここでは `powershell -NoLogo` と引数を付けたので、閉じずに残ります。`:bdelete` で閉じてください。

## 25.5 保存のたびに clang-format で整形する

第20章では、`gq` で選んだ範囲を clang-format で整形しました。保存のたびに、ファイル全体を自動で整形するようにします。

### clangd に整形を頼む

clangd は、clang-format と同じ整形の機能を内蔵していて、LSP の「整形」の要求に応えます。プロジェクトの `.clang-format`（第20章で作ったもの）の規則も読みます。そこで、保存する直前（`BufWritePre`）に、`vim.lsp.buf.format()` で clangd に整形を頼む autocmd を作ります。プラグインを増やす必要はありません。

`lua\my\lsp.lua` の `LspAttach` の `callback` の最後に、次を加えてください。

```lua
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
```

そして、`LspAttach` の autocmd の外（ファイルの最後）に、整形を一時的に止めるキーを加えます。

```lua
-- 保存時の整形を切り替える（古いコードを少しだけ直したいときなどに止める）
vim.keymap.set("n", "<leader>tf", function()
  vim.g.format_on_save = vim.g.format_on_save == false
  vim.notify("保存時の整形: " .. (vim.g.format_on_save and "オン" or "オフ"))
end, { desc = "保存時の整形を切り替える" })
```

コードを見ていきましょう。

- **`client:supports_method("textDocument/formatting")`**：言語サーバーが整形に対応しているかを確かめます。第20章のインレイヒントと同じ書き方です。
- **`buf = ev.buf`**：このバッファだけの autocmd にします（0.12 まではこのキーの名前が `buffer` でした。0.13 でも `buffer` と書けます）。clangd がつながっていないバッファ（Lua の設定ファイルなど）は整形されません。
- **`nvim_clear_autocmds`**：`:lsp restart` などで clangd がつなぎ直すと、`LspAttach` がもう一度呼ばれます。そのたびに autocmd が増えないように、このバッファの分を消してから作ります。第15章で、`:source` のたびに autocmd が増える問題をグループで防いだのと同じ考え方です。
- **`vim.lsp.buf.format()`**：言語サーバーに整形を頼み、結果をバッファに反映します。`id = client.id` で clangd を指定し、`timeout_ms` で最大 1 秒待ちます。保存の前に終わる必要があるので、結果を待つ（同期の）呼び出しです。
- **`vim.g.format_on_save`**：自分で決めたグローバル変数です。最初は値がない（`nil`）ので、`~= false` は真になり、整形されます。`<leader>tf` で `false` と `true` を切り替えます。

### 試す

`:restart` して `src\word_counter.cpp` を開き、わざと書式を崩してみましょう。

```cpp
std::size_t word_counter::total() const
{
        return    word_total_;
}
```

`:w` で保存すると、`return word_total_;` に整えられます。

> **初めて整形したとき**
> 既存のファイルが `.clang-format` の規則と少しでも違うと、最初の保存でファイルのあちこちが書き換わることがあります。gitsigns.nvim の記号で、どこが変わったかがすぐにわかります。整形による変更は、機能の変更と混ぜずに、「整形だけのコミット」として別にコミットするのが、チームで開発するときの作法です。整形してほしくないときは、`<leader>tf` で止めてから保存してください。

> **conform.nvim**
> clangd がないファイル（CMakeLists.txt や JSON など）も、それぞれの整形の道具で整えたいときは、整形のためのプラグイン conform.nvim がよく使われます。本書の範囲では、C++ の整形は clangd で足りるので、入れません。

## 25.6 取り消しの木を見る：:Undotree

第4章と第8章で、Neovim は取り消しの履歴を木の形で持っていて、`g-` と `g+` でたどれる、と学びました。Neovim には、この木を画面に表示する `:Undotree` が付属しています（0.12 で加わりました）。ただし、標準では読み込まれていないので、`:packadd` で読み込みます。`lua\my\keymaps.lua` に次を加えてください。

```lua
-- 取り消しの木を表示する（Neovim 付属のプラグイン）
vim.cmd.packadd("nvim.undotree")
vim.keymap.set("n", "<leader>u", "<Cmd>Undotree<CR>", { desc = "取り消しの木を開く・閉じる" })
```

`:packadd nvim.undotree` は、Neovim に付属しているけれど標準では読み込まれないプラグインを読み込むコマンドです。第12章で見た `pack` の仕組みでは、`start` のプラグインは起動時に読み込まれ、`opt` のプラグインは `:packadd` で読み込んだときだけ使えます。`nvim.undotree` は Neovim に付属する `opt` のプラグインです。

試してみましょう。適当なファイルで、次の順に操作します。

1. 1 行目に `aaa` と書いて `<Esc>`。
2. `u` で取り消す。
3. 今度は `bbb` と書いて `<Esc>`。

`u` で戻ってから別の編集をしたので、`aaa` の変更は「枝分かれした別の枝」になりました。`<leader>u` を押すと、取り消しの木のウィンドウが開きます（第14章で `splitright` をオンにしたので、右側に開きます）。木のウィンドウで `j` や `k` でカーソルを動かすと、バッファがその時点の内容に変わります。`aaa` を書いた時点の行に移れば、`aaa` が戻ってきます。もう一度 `<leader>u` を押すと、木のウィンドウが閉じます。

第14章で `undofile` を有効にしたので、この履歴はファイルを閉じても残ります。昨日の作業の途中の状態に戻りたい、というときにも使えます。

## 25.7 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| gitsigns.nvim の記号が出ない | そのファイルが Git で管理されていない（`git status` で確かめる）か、まだコミットが 1 つもない。`git` コマンドがパスにない場合も動かない。`:messages` にエラーが出ていないかも見る |
| `]c` で何も起きない | 今のバッファに変更がない、または Git で管理されていないので、キーマップが作られていない |
| 記号と診断の `E` が重なって、片方しか見えない | 25.2 節の囲みのとおり、`signcolumn` を `"yes:2"` にする |
| ターミナルで `<Esc>` がすぐに効かない | `<Esc><Esc>` のキーマップのため、2 回目を待っている。1 回だけ送りたいときは、少し待つ |
| `<leader>tt` で `powershell` が見つからない | 通常は起こらない。PowerShell 7 を使いたいときは `pwsh -NoLogo` に変える |
| 保存しても整形されない | clangd がつながっていない（`:checkhealth vim.lsp`）か、`<leader>tf` でオフにしている。`:lua =vim.g.format_on_save` で確かめる |
| 保存すると、考えていたのと違う書式になる | `.clang-format` がないか、別の場所の `.clang-format` が使われている。clangd は、ファイルのフォルダーから上へ向かって `.clang-format` を探す |
| `:Undotree` が「コマンドではありません」となる | `vim.cmd.packadd("nvim.undotree")` が実行されていない。`:packadd nvim.undotree` を手で実行して確かめる |

## まとめ

- textkit を Git で管理し、`.gitignore` にビルドの結果などを書きました。
- gitsigns.nvim で、変更した行に記号が付きます。`]c`、`[c` でハンクを移動し、`<leader>hp` で確かめ、`<leader>hs` でステージ、`<leader>hr` で取り消し、`<leader>hb` で作者を見ます。`ih` はハンクのテキストオブジェクトです。
- 差分モードでは、`]c`、`[c`、`do`、`dp` で 2 つの版を比べて取り込みます。`<leader>hd` で Git の版と、`:diffsplit` で別のファイルと比べます。
- ターミナルは Neovim のバッファです。ターミナルモードとノーマルモードを `i` と `<Esc><Esc>`（自作のキーマップ）で行き来し、`<leader>tt` で下に PowerShell を開きます。
- clangd の整形の機能を使い、`BufWritePre` で保存のたびに整形します。`<leader>tf` で止められます。
- `:packadd nvim.undotree` で、取り消しの木を表示する `:Undotree` が使えます。

これで第4部は終わりです。Neovim を C++ の開発環境として使うための道具がそろいました。第5部では、ここまで設定として書いてきた Lua を、1 つのプラグインとしてまとめる方法を学びます。cxxkit.nvim の開発が始まります。

## 練習問題

1. 関数を 1 つ丸ごと消して保存し、`[c` でそのハンクへ移動してください。記号はどう表示されますか。`<leader>hr` で元に戻してください。
2. `dih` は何をするでしょうか。変更を加えた行の上で試し、`u` で戻してください。
3. `<leader>hd` の差分モードで、インデックスの版のウィンドウで `dp` を押すと何が起きますか。同じウィンドウで `do` を押して `:w` したときと比べてください。
4. `<leader>tt` で開いたターミナルで `ctest --test-dir build\debug` を実行し、ターミナルを閉じずに上のウィンドウでソースを直す、という作業の流れを試してください。ターミナルのウィンドウを閉じずに隠すにはどうすればよいでしょうか（ヒント：ターミナルのバッファは `bufhidden` が `hide` です）。
5. `vim.lsp.buf.format()` は、`range` を指定すると一部だけを整形できます。ビジュアルモードで選んだ範囲だけを整形するキーマップを作ってください（第20章の `gq` と比べてみましょう）。

（答えの例：1. 消した行の 1 つ上の行に `▁` が表示される。ファイルの最初の行を消したときは `▔` になる／2. カーソルのあるハンクを削除する。追加した行のハンクなら追加した行が消え、変更したハンクなら今の内容の行が消える。変更前に戻すのは `<leader>hr`（`dih` ではない）／3. インデックスの版のウィンドウで `dp` を押すと、その内容が今のバッファに送られ、今のバッファのその変更がインデックスの版に戻る（今のバッファで `do` を押したのと同じ）。保存するまでファイルは変わらない。インデックスの版のウィンドウで `do` を押すと、今のバッファの変更が取り込まれ、`:w` で保存するとその変更がステージされる（`<leader>hs` と同じ結果）／4. ターミナルのウィンドウで `<Esc><Esc>` を押してから `:close`（または `<C-w>c`）でウィンドウを閉じても、バッファは隠れているだけで、PowerShell は動き続けている。`:ls` で番号を見て `:sbuffer 番号` で戻れる。第22章の `<leader>fb` でも選べる／5. `vim.keymap.set("x", "<leader>F", function() vim.lsp.buf.format({ range = { start = vim.api.nvim_buf_get_mark(0, "<"), ["end"] = vim.api.nvim_buf_get_mark(0, ">") } }) end)` のように書けるが、ビジュアルモードの途中では `'<` と `'>` がまだ更新されていない。`vim.lsp.buf.format()` は、ビジュアルモードで呼ぶと選んだ範囲を整形する（`:help vim.lsp.buf.format()` の `range` の説明）ので、`vim.keymap.set("x", "<leader>F", vim.lsp.buf.format)` でよい。`gq` も同じく範囲を整形する。`gq` は `formatexpr` を通すのに対し、こちらは直接 LSP に頼む）

## 参照した情報源

- gitsigns.nvim の README と `doc/gitsigns.txt`（2026年12月の main、最新のタグ v2.1.0）：Neovim 0.12.0 以上が必要なこと、設定が不要なこと、既定の記号（`gitsigns-config-signs`）、`on_attach` のキーマップの例（`vim.wo.diff` を見る `]c`、`[c`、`stage_hunk`、`reset_hunk`、ビジュアルモードの範囲、`preview_hunk`、`preview_hunk_inline`、`blame_line`、`diffthis`、`setqflist`、`toggle_current_line_blame`、`select_hunk`）、`:Gitsigns setqflist all`、`diffthis()`（インデックスと比べたときは開いたバッファを編集でき、保存するとインデックスが更新される）
- `:help diff`（`:diffsplit`、`:diffthis`、`:diffoff`、`:diffupdate`、`]c`、`[c`、`do`、`dp`）、`:help 'diffopt'`、`:help 'signcolumn'`（`yes:2`）
- `:help terminal`（`terminal-input`：ターミナルモード、`<C-\><C-n>`、`<C-\><C-o>`、`:tnoremap` の例）、`:help :terminal`（引数のないときは `shell`、`TermOpen` と `startinsert`）、`:help default-autocmds`（`nvim.terminal`：引数なしで開いたターミナルはエラーなしで終わると閉じる、`[Process exited]` の表示）、`:help terminal-config`（ターミナルのバッファの既定のオプション、`bufhidden` が `hide`）、`:help shell-powershell`、`:help gF`（`eval.c (30)` の形）
- `:help lsp-format`（`LspAttach` で `BufWritePre` に `vim.lsp.buf.format()` を登録する例）、`:help vim.lsp.buf.format()`、`:help nvim_clear_autocmds()`
- `:help package-undotree`、`:help :Undotree`（`:packadd nvim.undotree` で読み込むこと、木のウィンドウでカーソルを動かすと取り消しの状態が変わること）、`:help standard-plugin-list`
- clangd が `.clang-format` を使って整形すること（https://clangd.llvm.org/features#formatting ）
