# 第44章 これからのNeovim

> **この章のねらい**：この本で作ってきたものを振り返り、これから先も自分の環境を保ち続けるための方法を身につけます。Neovim の版の決まり、新しい版に上げるときの手順、変更点の読み方、不具合の切り分けと報告のしかた、情報の追い方を学びます。

この本は Neovim 0.13 に合わせて書きました。Neovim は今も活発に開発されていて、新しい版が出るたびに、機能が増え、ときには動きが変わります。この本の内容も、少しずつ古くなっていきます。

最後の章では、新しい版に付いていくための方法をまとめます。

## 44.1 この本で作ったもの

| 部 | 身につけたこと | 作ったもの |
|---|---|---|
| 第1部 はじめの一歩 | インストール、モード、オペレーターとモーション、バッファとウィンドウ | textkit を写して、移動と編集の練習台にした |
| 第2部 Vimの操作を身につける | 検索と置換、レジスタとマクロ、ドット繰り返し、Ex コマンド、quickfix | textkit のコードを読み、書き換えた |
| 第3部 Luaで設定を書く | `init.lua`、Lua、オプションとキーマップ、autocmd、API | 自分の設定（`lua\my\` の下に分けた設定） |
| 第4部 C++開発環境を組み立てる | lazy.nvim、Tree-sitter、clangd、補完、telescope、ビルド、デバッグ、Git | C++ を書くための自分の設定 |
| 第5部 拡張機能の基礎 | プラグインの形、バッファとウィンドウ、extmark、非同期処理、ヘルプとヘルスチェック | cxxkit.nvim の最初の機能 |
| 第6部 C++支援プラグインを作り込む | 設計、CMake、テストランナー、診断、LSP、Tree-sitter のクエリ | cxxkit.nvim の主な機能 |
| 第7部 品質と公開 | テスト、型注釈、速さ、公開 | cxxkit.nvim v1.0.0 |
| 第8部 発展：C++とつなぐ | LuaJIT の FFI、msgpack-RPC | textkit の DLL と、Neovim に書き込む C++ の道具 |

手元には、3 つのものが残っています。

- **自分の設定**：`%LOCALAPPDATA%\nvim` にあり、Git で記録しています。
- **textkit**：C++ のライブラリです。テスト、FFI のための DLL、msgpack-RPC のクライアントが加わりました。
- **cxxkit.nvim**：ヘッダーとソースの切り替え、CMake のビルド、テストの実行、clang-tidy の診断、clangd の拡張、定義の雛形づくりなどができるプラグインです。GitHub に公開し、v1.0.0 のタグを付けました。

どれも、これから先も自分で育てていくものです。

## 44.2 Neovim の版

### 版の番号

Neovim の版は `0.13.0` のような 3 つの数で表します。2 つ目の数が上がる版（0.12 から 0.13 など）で、新しい機能が入り、動きが変わることもあります。3 つ目の数が上がる版（0.13.0 から 0.13.1 など）は、主に不具合を直すための版です。

今の版は、PowerShell で `nvim --version` を実行するか、Neovim の中で `:version` を実行すると分かります。Lua からは `vim.version()` で、設定の中で版によって分けるときは `vim.fn.has("nvim-0.13")` で確かめます（第31章）。

### 安定版と nightly

リリースページ（https://github.com/neovim/neovim/releases）には、2 種類の版があります。

| 種類 | 中身 | 向いている人 |
|---|---|---|
| 安定版（stable） | 番号の付いたリリース | ふだんの仕事に使う人。この本の読者 |
| nightly | 開発中のコードを毎日ビルドしたもの | 次の版の変更を早く試したい人。プラグインの作者 |

ふだんは安定版を使います。nightly は、次の版で何が変わるかを先に確かめたいとき、たとえば cxxkit.nvim が次の版でも動くかを確かめたいときに使います（44.4）。

### 変わらないものと、変わるもの

第43章で見たとおり、API の関数は、一度リリースされると引数と戻り値の形が変わりません（`:help api-contract`）。古くなった関数も、Neovim 2.0 までは消されません。

それ以外のもの、たとえば Lua の `vim.*` の関数、オプションの既定値、組み込みのキーマップなどは、版によって変わることがあります。古くなったものは、すぐには消されず、まず `:help deprecated` に載ります。そのあとの版で消されます。

## 44.3 変更点を読む

新しい版の変更点は、`:help news` にまとまっています。Neovim の中で読めるので、新しい版に上げたら、まずここを開きます。ひとつ前の版の変更点は、`:help news-0.12` のように版の番号を付けて開きます。

`:help news` は、次の節に分かれています。

| 節 | 中身 | すること |
|---|---|---|
| BREAKING CHANGES（`:help news-breaking`） | 設定やプラグインを直す必要があるかもしれない変更 | 必ず読み、自分の設定と cxxkit.nvim に関係するものを探す |
| NEW FEATURES（`:help news-features`） | 新しい機能 | 使えそうなものに目を通す |
| CHANGED FEATURES（`:help news-changed`） | 動きが変わった機能 | 関係しそうなものを読む |
| REMOVED FEATURES（`:help news-removed`） | 消された機能 | 使っていないかを確かめる |
| DEPRECATIONS（`:help news-deprecations`） | 古くなった機能。中身は `:help deprecated-0.13` | 使っているものを、早めに書き換える |

### 0.13 の変更点から

0.13 の変更点から、この本に関係するものをいくつか挙げます。どれも `:help news` に載っています。

- `nvim_create_autocmd()` などの `buffer` というキーの名前が `buf` に変わりました。古い名前も、互換のために受け付けます。この本のサンプルは、`buf` で書いています。
- Vimscript の `rpcrequest()` と `rpcnotify()` が古いものになりました。第43章では、Lua の `vim.rpcrequest()` を使いました。
- `vim.keymap.set()` と `vim.keymap.del()` が、`lhs` に文字列の配列も受け付けるようになりました。同じ動作を複数のキーに割り当てるときに使えます。
- `:helptags` が、ヘルプのタグを Tree-sitter の vimdoc パーサーで探すようになりました。第31章と第41章のヘルプのファイルにも関係します。
- 安全のため、端末の UI（TUI）や `--remote` は、サーバーの側から API を呼ばれることを、既定で断るようになりました。第43章の「RPC でつないだ相手は何でもできる」という話に関係する変更です。

このように、変更点を読むときは「自分の設定と、自分のプラグインに関係があるか」を考えながら読みます。全部を覚える必要はありません。

## 44.4 版を上げる手順

新しい版に上げるときは、次の順で進めます。設定を壊しても戻れるように、先に記録してから上げるのが要点です。

1. **記録する**：自分の設定と `lazy-lock.json` を Git にコミットします（第18章）。プラグインの版も、今の組み合わせで記録されます。
2. **変更点を読む**：リリースページか、上げたあとの `:help news` で、BREAKING CHANGES を読みます。
3. **上げる**：第2章でインストールした方法で上げます。winget なら `winget upgrade Neovim.Neovim` です。
4. **確かめる**：`nvim --version` で版を確かめ、Neovim を起動して `:checkhealth` を実行します。
5. **ふだんどおり使う**：C++ のファイルを開き、補完、LSP、ビルド、テストなど、ふだん使う機能を一通り動かします。
6. **古い機能を探す**：しばらく使ったあとで `:checkhealth vim.deprecated` を実行すると、その起動のあいだに呼ばれた、古くなった機能が、呼んだ場所とともに一覧になります。
7. **自分のプラグインを確かめる**：cxxkit.nvim のテストを動かします（第38章）。
8. **直して記録する**：直したところをコミットします。

### 古くなった機能の見つけ方

古くなった機能を呼ぶと、Neovim は `vim.deprecate()` で警告を出します（第41章）。警告は 1 回しか出ないので、見逃したときは `:messages` で探すか、6 の `:checkhealth vim.deprecated` を使います。

自分の設定の中を、名前で探すこともできます。たとえば、`:help deprecated-0.13` に載っている名前を、第10章の `:grep` で、設定のフォルダー（`stdpath("config")`）の中から探します。

```vim
:execute "grep rpcrequest" fnameescape(stdpath("config"))
```

`:execute` は、続く式をつないだ文字列を、Ex コマンドとして実行します（`:help :execute`）。コマンドラインに `%` を書くと今のファイルの名前に置き換わってしまうので、`%LOCALAPPDATA%` のような書き方は使えません。

### 前の版に戻す

新しい版で困ったことが起きたときに、すぐ前の版に戻せるようにしておくと安心です。

第2章の方法 B（zip を展開する方法）なら、版ごとに別のフォルダーに展開して、並べて置けます。前の版のフォルダーを消さずに残しておけば、その中の `bin\nvim.exe` を直接起動して、前の版で作業を続けられます。

プラグインが原因のときは、第18章の手順で `lazy-lock.json` を前のコミットに戻し、`:Lazy restore` を実行します。

### nightly を並べて試す

次の版の変更を先に試したいときは、nightly の zip を、安定版とは別のフォルダーに展開します。

```powershell
Expand-Archive "$env:USERPROFILE\Downloads\nvim-win64.zip" -DestinationPath "$env:LOCALAPPDATA\Programs\nvim-nightly"
& "$env:LOCALAPPDATA\Programs\nvim-nightly\nvim-win64\bin\nvim.exe" --version
```

設定のフォルダーは安定版と同じものを使います。nightly で設定を書き換えると安定版にも効くので、試すだけにするか、第12章の `NVIM_APPNAME` で設定のフォルダーを分けます。

cxxkit.nvim のように公開しているプラグインは、GitHub Actions で nightly のテストも動かしておくと、次の版で動かなくなる変更に、リリースの前に気付けます（練習問題の 2）。

## 44.5 不具合を切り分けて報告する

おかしな動きに出会ったら、まず、どこに原因があるのかを切り分けます。

### 原因を絞る

1. **自分の設定か**：`nvim --clean` で起動して、同じことが起きるかを試します（第12章）。起きなければ、原因は自分の設定かプラグインにあります。
2. **どの設定か**：第17章の方法で、設定を半分ずつ外して、原因の行を探します。
3. **どのプラグインか**：プラグインの設定を 1 つずつ外して試します。lazy.nvim では、spec に `enabled = false` を書くと、そのプラグインを読み込まなくなります。
4. **版の違いか**：前の版や nightly でも起きるかを試します（44.4）。

### 最小の再現を作る

報告するときは、ほかの人の手元でも同じことが起きる、最小の手順を用意します。`:help bug-report` にも、再現できる例を必ず付けるように、と書かれています。

`nvim --clean` に、問題に関係する設定だけを書いた Lua のファイルを `-S` で読ませると、自分の設定に左右されない再現が作れます。

```lua
-- repro.lua：問題に関係する設定だけを書く
vim.o.number = true
vim.keymap.set("n", "<Space>x", function()
  print(vim.api.nvim_buf_line_count(0))
end)
```

```powershell
nvim --clean -S repro.lua sample.cpp
```

`-S` は、最初のファイルを読んだあとで、そのファイルを実行します（`:help -S`）。

### どこに報告するか

| 原因 | 報告先 |
|---|---|
| Neovim 本体 | https://github.com/neovim/neovim/issues（`:help bug-report`） |
| プラグイン | そのプラグインの GitHub のリポジトリーの Issues |
| 自分の cxxkit.nvim | 自分で直す。直す前に、再現するテストを書く（第38章） |

報告する前に、同じ報告が無いかを検索します。報告には、`nvim --version` の出力、最小の再現の手順、期待した動きと実際の動きを書きます。

## 44.6 情報の追い方

| 情報 | 場所 |
|---|---|
| 変更点 | `:help news`（Web では https://neovim.io/doc/user/news.html） |
| 古くなった機能 | `:help deprecated` |
| リリース | https://github.com/neovim/neovim/releases |
| ドキュメント全体 | `:help`（Web では https://neovim.io/doc/） |
| 今後の予定 | https://neovim.io/roadmap/ |
| 使っているプラグインの変更 | 各プラグインのリポジトリーの Releases や CHANGELOG |

Web のドキュメントは、開発中の版に合わせて更新されていることがあります。手元の版の説明は、Neovim の中の `:help` で読むのが確実です。

プラグインの更新は、第18章のとおり、`:Lazy update` のあとに起動して確かめ、問題がなければ `lazy-lock.json` をコミットします。更新の画面には、どのコミットが入ったかが表示されるので、気になるものはリポジトリーで変更点を読みます。

## 44.7 これからの学び方

この本で身につけたことは、Neovim の使い方の一部です。ここから先は、自分の仕事に合わせて、必要なものを足していきます。

- **ヘルプを読む**：`:help` は、Neovim のいちばん確かな情報源です。分からないことがあったら、まず `:help` と `:helpgrep` で探す習慣を続けます。
- **ほかのプラグインのコードを読む**：この本で使った lazy.nvim や mini.nvim、telescope.nvim などは、Lua で書かれています。気になる機能があったら、そのコードを開いて読むと、API の使い方の実例が見つかります。`:help lua-plugin` も、プラグインを書くときの指針として読み返す価値があります。
- **cxxkit.nvim を育てる**：自分の仕事で「これが Neovim の中でできれば」と思ったことを、機能として足していきます。新しい機能を足すときは、第32章の設計メモに書き、第38章のテストを書き、第41章の手順で版を上げます。
- **Neovim に関わる**：Neovim 本体の開発の決まりは `:help dev` にあります。ドキュメントの誤りの修正のような小さなことからでも、開発に参加できます。

## 44.8 読まないもの

- **Neovim をソースからビルドする**：開発中の最新のコードを自分でビルドすることもできます（Neovim のリポジトリーの `BUILD.md`）。この本では、リリースページのビルド済みの版だけを使います。
- **nightly をふだん使う**：nightly は、開発中の変更がそのまま入るので、ときに不具合があります。ふだんの仕事には安定版を使います。
- **git bisect で原因のコミットを探す**：Neovim 本体の不具合が、どの変更で入ったかを探す方法です。ソースからビルドできることが前提なので、この本では扱いません。

## 44.9 試す

### 変更点を読む

1. `:help news` を開き、BREAKING CHANGES の節を読みます。自分の設定か cxxkit.nvim に関係しそうな項目を、3 つ選んでメモします。
2. `:help deprecated-0.13` を開き、載っている名前を、自分の設定の中で `:grep` で探します。

### 古い機能を探す

1. ふだんどおり C++ のファイルを開いて、LSP、補完、ビルド、テストを一通り動かします。
2. `:checkhealth vim.deprecated` を実行し、古くなった機能が呼ばれていないかを確かめます。呼ばれていたら、呼んだ場所を見て、自分の設定かプラグインかを見分けます。

### Git に記録する

設定を直したら、自分の設定のフォルダーで記録します。

```powershell
git add -A
git commit -m "Neovim 0.13 の変更点に合わせる"
```

## 44.10 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| 版を上げたら、起動時にエラーが出る | 自分の設定が、消された機能や変わった機能を使っている。エラーの行を見て、`:help news` の BREAKING CHANGES と REMOVED FEATURES を確かめる |
| 版を上げたら、プラグインがエラーを出す | プラグインが新しい版に対応していない。`:Lazy update` でプラグインを更新するか、プラグインの Issues を見る。急ぐときは、前の版の Neovim に戻す |
| `:checkhealth vim.deprecated` で何も出ない | 古くなった機能が、その起動のあいだに呼ばれていない。ふだん使う機能を動かしてから、もう一度実行する |
| `nvim --version` が、上げる前の版のまま | 別の場所の `nvim.exe` が先に見つかっている。PowerShell で `Get-Command nvim -All` を実行して、どこの `nvim.exe` があるかを確かめる |
| `nvim --clean -S repro.lua` で、`repro.lua` が読まれない | `-S` のあとにファイル名を書いていないか、`repro.lua` のあるフォルダーで実行していない。フルパスで書いて試す |

## まとめ

- Neovim の版は 3 つの数で表し、2 つ目の数が上がる版で機能が増え、動きが変わることもあります。ふだんは安定版を使い、次の版の確認には nightly を使います。
- 新しい版の変更点は `:help news` で読みます。BREAKING CHANGES を必ず読み、自分の設定とプラグインに関係があるかを考えます。
- 版を上げる前に、設定と `lazy-lock.json` を記録します。上げたら `:checkhealth` と `:checkhealth vim.deprecated` で確かめ、自分のプラグインのテストを動かします。
- 不具合に出会ったら、`nvim --clean` で原因を絞り、最小の再現を作ってから報告します。
- 手元の版のいちばん確かな情報源は `:help` です。

この本は、これで終わりです。Neovim は、使う人が自分で形を作っていくエディターです。この本で作った設定と cxxkit.nvim を、これからの仕事に合わせて育てていってください。

## 練習問題

1. 今使っている Neovim で `:help news` を開き、NEW FEATURES の節から、自分の設定で使ってみたい機能を 1 つ選んで、設定に取り入れてください。
2. 第38章の cxxkit.nvim の GitHub Actions のワークフローで、Neovim の版を `v0.13.0` と `nightly` の 2 つで動かすようにしてください。
3. 自分の設定に、Neovim の版が 0.13 より古いときに、起動時に警告を出す処理を加えてください。
4. 次のうち、Neovim の版を上げる前にしておくべきことはどれでしょうか。(a) 設定を Git にコミットする (b) `lazy-lock.json` を消す (c) プラグインをすべて消す
5. ある機能が動かないとき、`nvim --clean` では正しく動きました。次に何をすればよいでしょうか。

（答えの例：1. たとえば、0.13 では `vim.keymap.set()` の `lhs` に配列を渡せるようになったので、同じ動作の 2 つのキーマップを 1 つの呼び出しにまとめる。`:help vim.keymap.set()` で書き方を確かめてから使う／2. `matrix` に `nvim: [v0.13.0, nightly]` を加え、`rhysd/action-setup-vim` の `version:` を `${{ matrix.nvim }}` にする。nightly のテストが失敗しても全体を失敗にしたくないときは、そのジョブだけ `continue-on-error` を使う方法もある／3. `init.lua` の最初に `if vim.fn.has("nvim-0.13") == 0 then vim.notify("この設定は Neovim 0.13 以上を前提にしています", vim.log.levels.WARN) end` と書く／4. (a)。(b) は前の版に戻す手がかりを消してしまい、(c) は必要ない／5. 原因は自分の設定かプラグインにあるので、第17章の方法で設定を半分ずつ外し、原因の行やプラグインを探す。見つかったら、それが自分の設定の誤りか、プラグインの不具合かを見分け、プラグインの不具合なら最小の再現を作って報告する）

## 参照した情報源

- `:help news`、`:help news-breaking`、`:help news-features`、`:help news-changed`、`:help news-removed`、`:help news-deprecations`、`:help news-0.12`、`:help deprecated`、`:help deprecated-0.13`、`:help api-contract`
- `:help bug-report`、`:help --clean`、`:help -S`、`:help :checkhealth`、`:help vim.version()`、`:help has()`、`:help lua-plugin`、`:help dev`、`:help :helpgrep`、`:help vim.keymap.set()`
- Neovim 0.13.0 のソース `runtime/lua/vim/deprecated/health.lua`（`:checkhealth vim.deprecated` が、その起動のあいだに呼ばれた古い機能を、呼んだ場所とともに一覧にすること）
- Neovim のリポジトリーの README（ドキュメント、ロードマップ、変更点の Web のページ、リリースページの場所）
- rhysd/action-setup-vim の README（Neovim の `version: nightly` を指定できること）
