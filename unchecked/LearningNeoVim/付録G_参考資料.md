# 付録G 参考資料

> **この付録のねらい**：本書を書くときに参照した資料を、種類ごとにまとめます。本文を読み終えたあと、さらに深く知りたいときの入り口として使ってください。

各章の終わりの「参照した情報源」には、その章で確かめた細かい点まで書きました。この付録では、それらを資料ごとにまとめ直し、どの章で使ったかを「章」の列に示します。

## G.1 Neovim のヘルプ

本書の説明のもとになったのは、Neovim 0.13 に付属するヘルプです。どれも `:help` のあとにファイルの名前を書けば開けます。いちばん多く引いたものから並べました。

| ヘルプ | 中身 | 章 |
|---|---|---|
| `:help lua.txt` | Lua から使う Neovim の機能（`vim.*`、`vim.fs`、`vim.system()`、`vim.keymap` など） | 12〜19, 21, 26〜44 |
| `:help options.txt` | すべてのオプション | 3〜7, 9〜12, 14, 16〜18, 20, 21, 23, 25, 26, 28, 31, 33, 38 |
| `:help api.txt` | `nvim_*` の API 関数、RPC、extmark | 1, 15〜17, 25〜31, 33〜38, 40, 43, 44 |
| `:help vimfn.txt` | Vimscript の関数（`vim.fn` から呼べるもの） | 12, 15, 16, 18, 27, 28, 30, 31, 33〜35, 38, 42〜44 |
| `:help news.txt` | 0.13 で変わったこと | 1, 5, 8, 18〜20, 28〜31, 44 |
| `:help news-0.12.txt` | 0.12 で変わったこと | 1, 37, 44 |
| `:help lua-guide.txt` | Lua で設定を書く入門 | 1, 15〜17 |
| `:help lua-plugin.txt` | Lua のプラグインの作り方の勧め | 26, 27, 31, 32, 40, 41, 44 |
| `:help luaref.txt` | Lua 5.1 の言語の説明 | 13, 16, 17, 26, 34, 38 |
| `:help luvref.txt` | `vim.uv`（libuv）の関数 | 27, 28, 30, 33, 40, 42 |
| `:help lua-async.txt` | `vim.async` の非同期処理 | 30, 33, 34 |
| `:help starting.txt` | 起動の手順、`--clean`、`-l`、フォルダーの場所 | 7, 11〜13, 15, 17, 38, 40, 43, 44 |
| `:help map.txt` | キーマップとユーザーコマンド | 14, 15, 27, 28, 31, 33, 34, 36, 40 |
| `:help autocmd.txt` | autocmd とイベント | 15, 20, 28〜30, 34, 35, 40 |
| `:help lsp.txt` | 組み込みの LSP クライアント | 11, 20, 21, 25, 36, 39 |
| `:help diagnostic.txt` | 診断（`vim.diagnostic`） | 20, 29, 34, 35 |
| `:help treesitter.txt` | Tree-sitter とクエリ | 19, 29, 31, 37, 38 |
| `:help quickfix.txt` | quickfix、`:make`、`:grep`、`errorformat` | 10, 23, 32〜34 |
| `:help health.txt` | `:checkhealth` とヘルスチェックの書き方 | 2, 12, 31, 44 |
| `:help helphelp.txt` | ヘルプの引き方と書き方 | 2, 3, 31, 32, 41, 44 |
| `:help channel.txt`、`:help remote.txt` | チャンネルと RPC、`--listen` と `--server` | 43 |
| `:help vim_diff.txt` | Vim と Neovim の違い、既定のキーマップと autocmd | 1, 3, 5, 14, 25 |
| `:help deprecated.txt` | 古くなった機能と、代わりに使うもの | 15, 36, 43, 44 |
| `:help dev.txt` | Neovim の開発の決まり（名前の付け方など） | 16, 32, 39, 44 |

編集の操作（第2部）のヘルプは、`:help motion.txt`、`:help change.txt`、`:help insert.txt`、`:help cmdline.txt`、`:help pattern.txt`、`:help windows.txt`、`:help editing.txt` などに分かれています。ヘルプの全体の目次は `:help` で開いた最初のページにあります。

## G.2 Neovim のサイトとソース

- Neovim 公式サイト：https://neovim.io/ （第1章）
- Neovim のリリース一覧：https://github.com/neovim/neovim/releases （第1章、第2章、第44章）
- Neovim のインストール手順（INSTALL.md の Windows の節）：https://github.com/neovim/neovim/blob/master/INSTALL.md （第2章）
- Neovim のリポジトリーの README（ドキュメント、ロードマップ、変更点のページの場所）（第44章）
- Neovim のソース（`runtime/` の Vim script と Lua の部分、`src/nvim/` の C の部分）：ヘルプに書かれていない細かい動きを確かめるために読みました（第11章、第12章、第14章、第15章、第17章、第19章、第23章、第27章、第28章、第30章、第31章、第33章、第34章、第36章、第37章、第39章〜第41章、第43章、第44章）

## G.3 プラグイン

本書で使ったプラグインです。どれも GitHub のリポジトリーの README と、`doc` フォルダーのヘルプを参照しました。

| プラグイン | 使ったところ | 章 |
|---|---|---|
| lazy.nvim（https://lazy.folke.io/ ） | プラグインマネージャー。spec、遅延読み込み、`dev`、`:Lazy profile` | 18, 21, 22, 26, 31, 40, 41 |
| tokyonight.nvim | カラースキーム | 18 |
| lualine.nvim、nvim-web-devicons | ステータスラインとアイコン | 18, 22 |
| nvim-treesitter（`main` ブランチ） | パーサーのインストール | 19 |
| nvim-treesitter-textobjects（`main` ブランチ） | 関数やクラスを選ぶテキストオブジェクト | 19 |
| blink.cmp（1.x、https://cmp.saghen.dev/ ）、friendly-snippets | 補完とスニペット | 21, 40 |
| telescope.nvim（https://github.com/nvim-telescope/telescope.nvim ）、plenary.nvim | ファジーファインダー | 22 |
| telescope-fzf-native.nvim（https://github.com/nvim-telescope/telescope-fzf-native.nvim ） | telescope の速い絞り込み | 22 |
| nvim-dap、nvim-dap-ui、nvim-nio | デバッガー | 24 |
| gitsigns.nvim | Git の変更の表示 | 25 |
| mini.nvim の mini.test（https://github.com/nvim-mini/mini.nvim/blob/main/TESTING.md ） | プラグインのテスト | 38, 39 |
| lazydev.nvim | lua-language-server に Neovim の API を教える | 39 |
| nvim-lspconfig | `lsp/lua_ls.lua` の書き方の手本 | 39 |
| im-switch.nvim | IME を切り替えるプラグイン（紹介のみ） | 15 |

## G.4 C++ と Lua のツール

| 資料 | 使ったところ | 章 |
|---|---|---|
| clangd の公式サイト：インストール（https://clangd.llvm.org/installation ）、設定（https://clangd.llvm.org/config ）、機能（https://clangd.llvm.org/features#formatting ）、独自の拡張（https://clangd.llvm.org/extensions ） | clangd の準備、`.clangd`、整形、ヘッダーとソースの切り替えと AST | 20, 23, 25, 35, 36 |
| clang-format のドキュメント「ClangFormat」「Clang-Format Style Options」 | 整形と `.clang-format` | 9, 20, 25, 30 |
| clang-tidy のドキュメント（https://clang.llvm.org/extra/clang-tidy/ ） | clang-tidy の使い方 | 35 |
| LLVM の Windows 向けインストーラー（Arm の LLVM インストールガイド https://learn.arm.com/install-guides/llvm-woa/ ） | PATH を自動で加えないこと | 20 |
| CMake のドキュメント：`CMAKE_EXPORT_COMPILE_COMMANDS`、cmake-presets(7)、ctest(1) | `compile_commands.json`、プリセット、テストの一覧 | 20, 23, 33, 34 |
| GoogleTest の「Quickstart: Building with CMake」とソース | テストの準備と、結果の JSON の形 | 24, 34 |
| codelldb の README、MANUAL.md、Wiki の「Windows」 | デバッグアダプター | 24 |
| Tree-sitter CLI の README とリリースページ、「Query Syntax」（https://tree-sitter.github.io/tree-sitter/using-parsers/queries/1-syntax.html ）、tree-sitter-cpp | パーサーのコンパイルとクエリ | 19, 37, 38 |
| ripgrep の README | `:grep` と `live_grep` | 10, 14, 22 |
| fd の README（https://github.com/sharkdp/fd ） | `find_files` | 22 |
| Universal Ctags のマニュアル ctags(1) | タグファイル | 11 |
| LuaJIT 2.1 のドキュメント（FFI の API と意味）、`jit/p.lua` | FFI とプロファイラー | 13, 40, 42 |
| lua-language-server の注釈（https://luals.github.io/wiki/annotations/ ）、設定（https://luals.github.io/wiki/settings/ ）、診断（https://luals.github.io/wiki/diagnostics/ ） | LuaCATS の型注釈 | 39 |
| MessagePack-RPC の仕様と MessagePack の仕様（`:help msgpack-rpc` に挙げられているもの） | C++ のクライアント | 43 |

## G.5 Windows と開発環境

| 資料 | 使ったところ | 章 |
|---|---|---|
| Windows Terminal のアクション（https://learn.microsoft.com/windows/terminal/customize-settings/actions ） | `Ctrl+V` の割り当てを外す | 2 |
| Nerd Fonts（https://www.nerdfonts.com/ ） | アイコンの入ったフォント | 2 |
| Git の Windows 向けインストール手順（https://git-scm.com/install/windows ） | Git を入れる | 18 |
| Microsoft Learn「Visual Studio の既定のキーボード ショートカット」 | Visual Studio のキーとの比較 | 11 |
| Microsoft Learn「Clang/LLVM support in Visual Studio CMake projects」、`VSLANG` 環境変数 | clang-cl と MSVC のメッセージの言語 | 23 |
| Microsoft のドキュメント「Visual Studio Developer Command Prompt and Developer PowerShell」 | 既定が 32 ビットであること、`Launch-VsDevShell.ps1` | 42 |
| zenhan の README と作者の記事 | IME をオフにする | 15 |
| winget のパッケージのマニフェスト | 各ツールのパッケージの名前 | 11, 20, 22, 39 |

## G.6 決まりごとと仕様

| 資料 | 使ったところ | 章 |
|---|---|---|
| LSP の仕様「Snippet Syntax」（https://microsoft.github.io/language-server-protocol/specification/#snippet_syntax ） | スニペットの書き方 | 21 |
| Semantic Versioning 2.0.0（https://semver.org/lang/ja/ ） | 版の番号の付け方 | 41 |
| Keep a Changelog 1.1.0（https://keepachangelog.com/ja/1.1.0 ） | 変更履歴の書き方 | 41 |
| GitHub Actions のドキュメント（https://docs.github.com/actions ）、actions/checkout と rhysd/action-setup-vim の README | テストを自動で動かす | 38, 44 |
| cppreference「C++ attribute: nodiscard」 | `[[nodiscard]]` の例 | 8 |

## G.7 本書が前提にした版

本書は、次の版を前提に書きました。新しい版では、名前や動きが変わっていることがあります。そのときは、G.1 のヘルプの `:help news.txt` と、各プラグインの README を先に確かめてください（第44章）。

| もの | 版 |
|---|---|
| Neovim | 0.13 系（ヘルプとソースは v0.13.0） |
| lazy.nvim | `stable` ブランチ |
| nvim-treesitter、nvim-treesitter-textobjects | `main` ブランチ（`master` ブランチとは書き方が違う） |
| Tree-sitter CLI | 0.26.1 以上 |
| blink.cmp | 1.x |
| gitsigns.nvim | v2.1.0 |
| codelldb | v1.12.3 |
| GoogleTest | 1.18.0 |
| Visual Studio | 2026 |

プラグインの README とヘルプは、2026年12月の時点のものを参照しました。

C++ のコードのうち、textkit の一部（第24章）、textkit の DLL と C の API（第42章）、msgpack-RPC のクライアント（第43章）は、Linux の GCC や clang++ でビルドして動きを確かめました。Windows の MSVC でのビルドと実行は、各章の手順のとおりに行ってください。
