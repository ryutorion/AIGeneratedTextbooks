# 第32章 cxxkitを設計する

> **この章のねらい**：第6部で cxxkit.nvim に加える機能を並べ、モジュールの分け方、外に見せるものと中だけで使うものの境目、状態の置き場所を決めます。決めたことは設計メモに書いて、プラグインと一緒に Git で管理します。コードでは、どの機能からも使う 2 つのモジュール、プロジェクトのフォルダーを見つける `project.lua` と、メッセージを出す `log.lua` を作ります。

第5部では、1 章に 1 つずつ機能を足してきました。機能が小さいうちは、それでうまくいきます。第6部では、CMake でのビルド、テストの実行、clang-tidy、clangd の拡張、Tree-sitter での定義の生成と、外部の道具と深くつながる機能を加えます。どれも「どのプロジェクトの話か」を知る必要があり、同じような処理が何度も出てきます。

C++ で、クラスを足すたびに思いついた場所に置いていくと、やがてヘッダーの依存がからまり、どこを変えるとどこが壊れるのかわからなくなります。cxxkit.nvim でも同じことが起きる前に、一度立ち止まって全体の形を決めます。

## 32.1 何を作るか

### 開発の流れに沿って並べる

C++ を書くときの毎日の流れは、おおよそ次のとおりです。

1. ヘッダーとソースを行き来しながら、コードを書く
2. ビルドして、コンパイルのエラーを直す
3. テストを動かして、失敗したテストを直す
4. 静的解析の指摘を直す

第4部で、この流れのそれぞれを Neovim でできるようにしました。ただ、ビルドは `:make`、テストはターミナル、静的解析は手で `clang-tidy` を実行、と、やり方がばらばらです。第6部では、この流れを cxxkit.nvim のコマンドでつなぎます。

| 機能 | コマンド | 使う外部の道具 | 章 |
|---|---|---|---|
| ヘッダーとソースの切り替え | `:CxxSwitch` | （clangd があれば使う） | 27、36 |
| `#pragma once` の挿入 | `:CxxPragmaOnce` | なし | 28 |
| 関数の行数の表示 | `:CxxFuncLines` | Tree-sitter（cpp） | 29 |
| 整形 | `:CxxFormat` | clang-format | 30 |
| プリセットの選択とビルド | `:CxxPreset`、`:CxxBuild` | CMake | 33 |
| テストの実行と結果の表示 | `:CxxTest` | GoogleTest の実行ファイル | 34 |
| 静的解析の結果を診断に出す | `:CxxTidy` | clang-tidy | 35 |
| clangd の拡張の利用、AST の表示 | `:CxxAst` | clangd | 36 |
| 宣言から定義の雛形を作る | `:CxxDefine` | Tree-sitter（cpp） | 37 |

### 作らないもの

何を作らないかも決めておきます。cxxkit.nvim は、IDE の代わりではありません。コンパイラー、CMake、clangd、clang-tidy、GoogleTest といった、すでにある道具を Neovim からつなぐ「接着剤」です。

- **ビルドの仕組みは作らない**：何をどの順にコンパイルするかは、CMake に任せます。cxxkit.nvim は `cmake` を動かして、結果を quickfix に入れるだけです。
- **コードの解析は作らない**：型や参照の解析は clangd に、静的解析は clang-tidy に任せます。
- **設定の画面は作らない**：設定は、第31章の `setup()` だけで受け取ります。

範囲を絞っておくと、外部の道具が新しくなったときに cxxkit.nvim の側で直すところが小さく済みます。

## 32.2 モジュールに分ける

### 今のモジュール

第31章の時点で、`lua\cxxkit\` には 8 つのモジュールがあります。

| モジュール | 役割 |
|---|---|
| `init.lua` | `setup()` と `info()` |
| `config.lua` | 設定 |
| `ui.lua` | フローティングウィンドウ |
| `health.lua` | `:checkhealth cxxkit` |
| `switch.lua` | `:CxxSwitch` |
| `header.lua` | `:CxxPragmaOnce` |
| `funclines.lua` | `:CxxFuncLines` |
| `format.lua` | `:CxxFormat` |

役割で分けると、3 つの層に分かれます。

```
利用者が呼ぶもの      init.lua    plugin\cxxkit.lua    ftplugin\c.lua
                          │              │                  │
                          ▼              ▼                  ▼
機能                 switch   header   funclines   format   （第6部の機能）
                          │       │        │          │
                          ▼       ▼        ▼          ▼
どの機能も使うもの    config    ui    （project）  （log）
```

上の層は下の層を `require()` してかまいませんが、下の層は上の層を `require()` しません。`config.lua` が `switch.lua` を読み込むことはありません。機能どうしも、なるべく互いを読み込まないようにします。C++ で、ライブラリの低い層のヘッダーが、高い層のヘッダーを `#include` しないようにするのと同じです。依存の向きが一方向なら、`config.lua` を変えても影響は上に向かってしか広がらず、機能を 1 つ消しても、ほかの機能は動き続けます。

### どの機能も使うもの

第6部の機能を並べてみると、どの機能にも共通する処理が 2 つあります。

- **どのプロジェクトか**：ビルドもテストも clang-tidy も、プロジェクトのフォルダー（`CMakePresets.json` のあるフォルダー）で動かします。今は `switch.lua` と `init.lua` が、それぞれ `vim.fs.root(path, ".git")` で探しています。
- **メッセージを出す**：どの機能も、`vim.notify("cxxkit: ...", vim.log.levels.WARN)` のように、毎回「`cxxkit: `」と重要度を書いています。

この 2 つを、`project.lua` と `log.lua` にまとめます。図の、かっこの付いた 2 つです。

第6部で加える機能は、1 つの機能に 1 つのモジュールを基本にします。外部の道具を動かすモジュールが大きくなりそうなときは、次の節で述べる理由から、「道具を動かす部分」と「道具の出力を読み解く部分」を分けます。

## 32.3 外に見せるものと、中だけで使うもの

### 何が公開か

C++ のライブラリでは、`include\textkit\` のヘッダーが利用者に見せるもので、`src\` の中の関数や `detail` 名前空間は中だけで使うもの、と分けました。見せるものを変えると利用者のコードが壊れるので、慎重に変えます。中だけのものは、自由に変えられます。

Lua のプラグインには、`private` のような仕組みがありません。`require("cxxkit.config")` と書けば、誰でもどのモジュールでも読み込めます。そこで、何が公開かを文書で決めます。cxxkit.nvim では、次を公開とします。

- `require("cxxkit")`（`init.lua`）の関数：`setup()` と `info()`
- コマンド：`:CxxSwitch` など
- `<Plug>` のキーマップ：`<Plug>(CxxSwitch)` など
- 設定の名前：`skip_dirs` など
- ハイライトグループの名前：`CxxkitLongFunction` など

これら以外、たとえば `require("cxxkit.switch").find_counterparts()` は内部のものです。設定の中で使われても、cxxkit.nvim の都合で予告なく変えます。

公開のものは、利用者が自分の設定に書くものです。名前を変えると、利用者の設定が壊れます。変えるときは、第41章で扱う変更履歴で知らせ、しばらくは古い名前も使えるようにします。

> **名前の先頭の `_`**
> Neovim 本体の開発の決まりでは、名前を `_` で始めた関数（`_foo`）は、中だけで使うものという意味です（`:help dev`、`dev.txt` の「`@private`」の項）。Neovim 本体の Lua のモジュールにも、`vim._core` のように `_` で始まるものがあります。cxxkit.nvim は、モジュールごとに公開かどうかを決め、ヘルプに書く方法をとります。

### ヘルプに書く

公開かどうかは、利用者が読む場所に書いておかないと伝わりません。第31章の `doc\cxxkit.txt` に、6 つ目の節を加えます。目次にも 1 行加えます。

```help
6. Lua の関数					|cxxkit-lua|
```

```help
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
```

モードラインの行の前に加え、`:helptags` を実行し直します。

### テストしやすい形に分ける

第6部の機能は、外部の道具を動かし、その出力を読み解いて、Neovim の画面に出します。たとえば第35章の clang-tidy なら、次の 3 段です。

1. `clang-tidy` を動かして、出力の文字列を受け取る
2. 出力の文字列を読み解いて、「ファイル、行、桁、重要度、メッセージ」の並びにする
3. その並びを、`vim.diagnostic` で画面に出す

このうち 2 は、文字列を受け取ってテーブルを返すだけの関数にできます。Neovim のバッファにも画面にも触れず、外部の道具も要りません。C++ で言えば、副作用の無い自由関数です。こういう関数は、第38章で作るテストで、出力の見本の文字列を渡すだけで確かめられます。1 と 3 を混ぜて書くと、テストのたびに `clang-tidy` を動かし、画面を調べることになります。

そこで、「道具を動かす部分」と「出力を読み解く部分」を、関数として分けて書くことを決まりにします。

## 32.4 状態をどこに置くか

### 3 種類の状態

cxxkit.nvim が覚えておくことは、覚えておく範囲で 3 つに分かれます。

| 状態 | 例 | 置き場所 |
|---|---|---|
| Neovim 全体で 1 つ | 設定 | `config.lua` の `M.options` |
| プロジェクトごと | 選んだ CMake のプリセット（第33章） | `project.lua` の `state(root)` |
| バッファごと | 行数の表示をしているか、整形中のプロセス | 各モジュールの、バッファ番号をキーにしたテーブル |

モジュールのいちばん外側に書いたテーブル（`funclines.lua` の `enabled` など）は、第17章で見たとおり、`require()` が 1 回しか読み込まないので、Neovim の中に 1 つしかありません。C++ の、名前空間の中の `static` 変数にあたります。

### バッファの変数（vim.b）との違い

バッファごとの状態は、`vim.b[buf].cxxkit_enabled = true` のように、バッファの変数（`b:` 変数）にも置けます（`:help vim.b`）。`b:` 変数には、バッファが消されると一緒に消える、という便利な性質があります（`:help b:`）。

それでも cxxkit.nvim では、モジュールのテーブルに置きます。`b:` 変数は Vimscript の変数なので、入れられるのは Vimscript の値に変えられるものだけです。第30章の `vim.system()` が返すオブジェクトや、`vim.uv` のタイマーのような、メソッドを持った Lua の値は、そのままでは入れられません。また、`vim.b` から読み出したテーブルは写しなので、`vim.b.foo.bar = 1` のように中身だけを書き換えても、元の変数には反映されません（`:help lua-vim-variables`）。

その代わり、モジュールのテーブルは自分で片付ける必要があります。第30章の `funclines.lua` で、`BufWipeout` の autocmd で `disable()` を呼んだのは、そのためです。

`b:` 変数が向いているのは、利用者やほかのプラグインに見せたい状態です。たとえば、ステータスラインに「このバッファは行数を表示中」と出したい利用者がいれば、`b:` 変数に置いておくと、利用者は Vimscript からでも読めます。

### 保存しない

選んだプリセットは、Neovim を起動し直すと忘れます。ファイルに保存すれば次の起動でも使えますが、保存するファイルの場所、壊れていたときの扱い、ほかの人とプロジェクトを共有したときの扱いと、考えることが増えます。cxxkit.nvim では保存しないことにし、必要になったら、そのときに設計し直します。

第26章の `:Reload cxxkit` で読み込み直したときも、モジュールのテーブルは作り直されるので、状態は消えます。開発中に状態を消したいときに便利です。

## 32.5 project.lua を作る

`lua\cxxkit\project.lua` を、次の内容で作ります。

```lua
-- プロジェクトのフォルダーを見つけ、プロジェクトごとの状態を覚えておく
local M = {}

-- プロジェクトのフォルダーの目印。前にあるものから順に探す
local markers = { "CMakePresets.json", ".git" }

-- source（ファイルのパスか、バッファの番号）が属するプロジェクトのフォルダーを返す
-- 見つからなければ nil
function M.root(source)
  return vim.fs.root(source, markers)
end

-- プロジェクトのフォルダーごとの状態。キーはフォルダーのパス
local states = {}

-- root のプロジェクトの状態のテーブルを返す。初めてなら空のテーブルを作る
function M.state(root)
  root = vim.fs.normalize(root)
  if not states[root] then
    states[root] = {}
  end
  return states[root]
end

return M
```

- **`vim.fs.root(source, markers)`**：第27章で使いました。目印にリストを渡すと、まず `CMakePresets.json` を親のフォルダーへ向かって探し、見つからなければ、改めて `.git` を探します（`:help vim.fs.root()`）。`source` には、パスのほかにバッファの番号も渡せます。
- **`CMakePresets.json` を先にする**：1 つの Git のリポジトリーに、CMake のプロジェクトが複数入っていることがあります。そのときは、ファイルにいちばん近い `CMakePresets.json` のフォルダーを、そのファイルのプロジェクトとします。`CMakePresets.json` の無いプロジェクトでも、`.git` があれば見つかります。
- **`state(root)`**：プロジェクトのフォルダーのパスをキーにして、状態のテーブルを返します。最初に呼ばれたときに、空のテーブルを作ります。返すのはテーブルそのものなので、`project.state(root).preset = "debug"` のように書けば、次に `state(root)` を呼んだときにも残っています。

`vim.fs.normalize()` は、`\` を `/` にそろえるなど、パスの書き方を整えます（第27章）。同じフォルダーが `C:\Users\...` と `C:/Users/...` の 2 通りで渡されても、同じキーになるようにしています。

`state()` は、第33章で選んだプリセットを覚えるのに使います。

### 使う側を直す

`switch.lua` の `find_counterparts()` の中の 1 行を、次のように変えます。

```lua
  -- 2. プロジェクトのフォルダーの中
  local root = require("cxxkit.project").root(path)
```

`init.lua` の `info()` の中も、同じように変えます。

```lua
    table.insert(lines, "プロジェクト：" .. (require("cxxkit.project").root(path) or "（見つかりません）"))
```

textkit では、`CMakePresets.json` も `.git` も同じフォルダーにあるので、動きは変わりません。

## 32.6 log.lua を作る

`lua\cxxkit\log.lua` を、次の内容で作ります。

```lua
-- cxxkit.nvim のメッセージを出す。どのメッセージにも「cxxkit: 」を付ける
local M = {}

local function notify(msg, level)
  vim.notify("cxxkit: " .. msg, level)
end

-- 知らせるだけのメッセージ
function M.info(msg)
  notify(msg, vim.log.levels.INFO)
end

-- 処理はしたが、気をつけてほしいこと。または、処理をしなかった理由
function M.warn(msg)
  notify(msg, vim.log.levels.WARN)
end

-- 処理が失敗したこと
function M.error(msg)
  notify(msg, vim.log.levels.ERROR)
end

return M
```

これまで `vim.notify()` を呼んでいたところを、すべて `log.lua` に置き換えます。たとえば `header.lua` の

```lua
    vim.notify("cxxkit: ヘッダーではないので、#pragma once を入れません", vim.log.levels.WARN)
```

は、次のようになります。

```lua
    require("cxxkit.log").warn("ヘッダーではないので、#pragma once を入れません")
```

`header.lua`、`format.lua`、`funclines.lua`、`switch.lua`、`ftplugin\c.lua` の 10 か所です。`vim.log.levels` を書かずに `vim.notify()` を呼んでいたところ（`#pragma once はすでにあります`）は、`info()` にします。どこにあるかは、Neovim の中から次のコマンドで一覧にできます。

```vim
:vimgrep /vim\.notify/ ~/src/cxxkit.nvim/**/*.lua
:copen
```

`log.lua` 自身の中の 1 か所は、そのまま残します。

メッセージの出し方を 1 か所にまとめておくと、あとで変えたくなったときに 1 か所を直すだけで済みます。たとえば、メッセージをファイルにも書き残したくなったら、`notify()` に数行足せば、すべての機能のメッセージが残るようになります。

### エラーにするか、メッセージにするか

`log.lua` を作ったので、問題が起きたときにどうするかの決まりも、ここで決めておきます。

| 起きたこと | 例 | どうするか |
|---|---|---|
| 利用者の操作の誤り | ヘッダーでないファイルで `:CxxPragmaOnce` | `log.warn()` で知らせて、何もしない |
| 外部の道具の失敗 | clang-format が見つからない、エラーで終わった | `log.error()` で知らせる |
| 設定の誤り | `long_function_lines = "40"` | `error()` で止める（第31章） |
| プログラムの誤り | 関数に、あり得ない引数が渡された | `error()` で止める |

利用者の操作の誤りでエラー（`error()`）を出すと、スタックトレースが表示され、プラグインが壊れたように見えます。利用者が直せることは、何を直せばよいかがわかるメッセージにします。反対に、設定やプログラムの誤りは、黙って続けると、あとでわかりにくい形で問題が出ます（第31章の冒頭の例）。C++ で、入力の誤りは戻り値で知らせ、事前条件の違反は `assert` で止めるのと同じ使い分けです。

## 32.7 設計メモを残す

ここまで決めたことを、`cxxkit.nvim\DESIGN.md` に書いて、コードと一緒に Git で管理します。半年後に「なぜ選んだプリセットを保存しないのか」と思ったとき、答えがここにあります。C++ のプロジェクトの設計文書や、決めたことを記録する ADR（Architecture Decision Record）と同じ役割です。

```markdown
# cxxkit.nvim 設計メモ

## 目的

Windows で CMake と clangd を使って C++ を書くときの、Neovim の中の小さな作業をまとめて助ける。
大きな IDE の代わりではなく、すでにある道具（clangd、clang-format、clang-tidy、CMake、GoogleTest）を
Neovim からつなぐ「接着剤」にする。

## 機能と、作る章

（32.1 節の表）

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
| プロジェクトごとの状態（選んだプリセットなど） | `cxxkit.project.state(root)` | 同上 |
| バッファごとの状態（行数の表示、整形中のプロセス） | 各モジュールの、バッファ番号がキーのテーブル | バッファが消えたとき（`BufWipeout`） |

- 状態はファイルに保存しない。Neovim を起動し直したら、プリセットは選び直す。

## 決まり

- メッセージは `cxxkit.log` で出す。どのメッセージにも「cxxkit: 」が付く。
- 利用者の操作の誤り（ヘッダーでないファイルで `:CxxPragmaOnce` など）は、エラーにせず、メッセージで知らせる。
- プログラムの誤りと、設定の誤りは `error()` にする。
- 時間のかかる外部の道具は、必ず非同期で動かす。終わったときの処理は `vim.schedule()` の中で行う。
- モジュールどうしの `require()` は、関数の中で行う（第26章の `:Reload` のため）。
- 機能ごとの設定は、`build = { ... }` のように、機能の名前のテーブルにまとめる。
```

「機能と、作る章」の節には、32.1 節の表をそのまま写してください（本書の見本のコードの `DESIGN.md` には、表を入れてあります）。

最後の決まりは、第33章から効いてきます。ビルドの設定、テストの設定、clang-tidy の設定を、すべて同じ高さに並べると、`setup()` に渡すテーブルが長い一覧になり、どの設定がどの機能のものかわからなくなります。`build = { ... }` のように機能ごとにまとめれば、利用者は使う機能の設定だけを見ればよく、第26章で見た `vim.tbl_deep_extend()` が入れ子のテーブルの中まで重ねてくれるので、`build` の中の 1 つだけを変えることもできます。

## 32.8 試す

`:restart` して、確かめます。

1. textkit の `src\word_counter.cpp` を開いて `:CxxkitInfo` を実行します。「プロジェクト：」の行は、前と同じ textkit のフォルダーです。
2. `:CxxSwitch` で、`include\textkit\word_counter.h` に切り替わります。
3. `.cpp` のバッファで `:CxxPragmaOnce` を実行すると、前と同じ「`cxxkit: ヘッダーではないので、#pragma once を入れません`」が出ます。`log.lua` が「`cxxkit: `」を付けています。
4. `:helptags ~/src/cxxkit.nvim/doc` を実行してから、`:help cxxkit-lua` で、加えた節が開くことを確かめます。

`project.lua` の状態も確かめておきましょう。

```vim
:lua require("cxxkit.project").state(require("cxxkit.project").root(0)).memo = "テスト"
:lua =require("cxxkit.project").state(require("cxxkit.project").root(0))
```

2 つ目のコマンドで `{ memo = "テスト" }` と表示されれば、プロジェクトごとの状態が残っています。`include\textkit\word_counter.h` に切り替えてから 2 つ目のコマンドを実行しても、同じ表示になります。同じプロジェクトなので、同じテーブルが返るからです。`:Reload cxxkit` のあとで実行すると、`{}` に戻ります。

### Git に記録する

```powershell
cd $env:USERPROFILE\src\cxxkit.nvim
git add .
git commit -m "設計メモを書き、project.lua と log.lua を加える"
```

## 32.9 うまく動かないとき

| 症状 | 原因と対処 |
|---|---|
| `module 'cxxkit.log' not found` と出る | `log.lua` を `lua\cxxkit\` 以外の場所に作った。`lua\cxxkit\log.lua` に置く |
| メッセージの先頭が `cxxkit: cxxkit: ` になる | `log.lua` に置き換えるときに、メッセージの「`cxxkit: `」を消し忘れた |
| `:CxxkitInfo` のプロジェクトが、思ったより下のフォルダーになる | そのフォルダーにも `CMakePresets.json` がある。ファイルにいちばん近い `CMakePresets.json` のフォルダーがプロジェクトになる |
| `state()` に入れた値が、いつの間にか消えている | `:restart` か `:Reload cxxkit` をした。状態は保存しない決まりなので、起動し直すと消える |

## まとめ

- 機能を足す前に、作るものと作らないものを決めます。cxxkit.nvim は、すでにある道具を Neovim からつなぐ接着剤です。
- モジュールは、利用者が呼ぶもの、機能、どの機能も使うもの、の 3 つの層に分け、依存は上から下への一方向にします。
- Lua には `private` が無いので、何を公開するかを決めてヘルプに書きます。公開のものは慎重に変え、内部のものは自由に変えます。
- 外部の道具を動かす部分と、その出力を読み解く部分を分けると、読み解く部分をテストしやすくなります。
- 状態は、全体、プロジェクトごと、バッファごとに分けて置き場所を決めます。メソッドを持つ値や、中身を書き換えるテーブルは、`b:` 変数ではなくモジュールのテーブルに置きます。
- どの機能も使う処理は、`project.lua`（プロジェクトのフォルダーと状態）と `log.lua`（メッセージ）にまとめました。決めたことは `DESIGN.md` に残します。

次の章から、設計に沿って機能を加えていきます。最初は、第23章で作った `CMakePresets.json` を読み、プリセットを選んでビルドする `:CxxPreset` と `:CxxBuild` です。

## 練習問題

1. 1 つの Git のリポジトリー `mono\` の中に、`mono\app\CMakePresets.json` と `mono\lib\CMakePresets.json` の 2 つの CMake のプロジェクトがあるとします。`project.lua` の目印の順を `{ ".git", "CMakePresets.json" }` に入れ替えると、`mono\app\src\main.cpp` のプロジェクトのフォルダーはどうなりますか。
2. `log.lua` に、`vim.g.cxxkit_quiet` が `true` のときは `info()` のメッセージを出さない、という機能を加えてください。
3. 32.4 節の表の 3 種類のほかに、「ウィンドウごと」の状態が必要になるのは、どんな機能でしょうか。
4. `funclines.lua` が行数を表示しているかを、ステータスラインに出せるようにするには、どうすればよいでしょうか。
5. 第29章で作った `funclines.lua` の中で、32.3 節の「道具を動かす部分」と「出力を読み解く部分」にあたるのは、それぞれどこでしょうか。

（答えの例：1. `.git` が先に探されるので、`mono\` になる。`vim.fs.root()` は、1 つ目の目印を親のフォルダーへ向かって探し切り、見つかればそこで終わる。2 つ目の目印は、1 つ目がどこにも無いときにしか探さない。`mono\` には `CMakePresets.json` が無いので、第33章のビルドが動かなくなる。ファイルにいちばん近い `CMakePresets.json` を見つけたいので、`CMakePresets.json` を先にする／2. `M.info()` の最初に `if vim.g.cxxkit_quiet then return end` を加える。`warn()` と `error()` は止めない／3. 1 つのバッファを 2 つのウィンドウに表示して、ウィンドウごとに違う表示をしたいとき。たとえば、片方のウィンドウだけに AST を表示する、片方のウィンドウだけを決まった行に固定する、など。`vim.w` か、ウィンドウの番号をキーにしたテーブルに置く／4. `funclines.lua` の `enable()` と `disable()` で、`vim.b[buf].cxxkit_funclines = true` または `nil` を設定する。ステータスラインからは `%{get(b:, 'cxxkit_funclines', v:false) ? '[行数]' : ''}` のように読める。`is_enabled()` を公開の関数にして、`require("cxxkit").funclines_enabled()` のように呼べるようにする方法もある。その場合は、ヘルプの `cxxkit-lua` の節にも書く／5. 道具は Tree-sitter のパーサーで、`M.refresh()` の中の `parser:parse()` とクエリの実行が「動かす部分」、取れたノードの範囲から行数を数える部分が「読み解く部分」にあたる。行数を数える部分を、`(開始行, 終了行) → 行数` を返す関数に分けると、テストしやすくなる）

## 参照した情報源

- `:help vim.fs.root()`（目印のリストを前から順に探すこと、バッファの番号も渡せること）、`:help vim.fs.normalize()`
- `:help vim.notify()`、`:help vim.log.levels`
- `:help vim.b`、`:help lua-vim-variables`（`vim.b` などから読んだテーブルは写しで、中身を書き換えても反映されないこと）、`:help b:`（`b:` 変数は、バッファが消されると一緒に消えること）
- `:help dev`（`dev.txt`：`_` で始まる名前は中だけで使うものという決まり）
- `:help lua-plugin`（プラグインの手引き）、`:help help-writing`、`:help :helptags`
- `:help :vimgrep`、`:help :copen`
