# 第12章 init.lua の置き場所と読み込み順

> **この章のねらい**：Neovim の設定ファイル `init.lua` をどこに置くか、Neovim が起動するときにどのファイルをどの順で読むかを理解します。最小の `init.lua` を作り、C++ ファイル用の設定を正しい場所に置けるようになります。

第2部では、`:set` で設定を変えて試してきました。`:set` で変えた設定は、Neovim を閉じると消えます。毎回使う設定は、ファイルに書いておく必要があります。

C++ のプログラムに例えると、`init.lua` は `main()` のようなものです。Neovim は起動すると、決まった場所にある `init.lua` を探して実行します。ただし、`main()` と違って、Neovim は `init.lua` のほかにも多くのファイルを決まった順で読み込みます。この順番を知っておくと、「書いた設定が効かない」ときに原因を探せます。

この章では Lua の文法には深入りしません。Lua は次の第13章で、オプションやキーマップの書き方は第14章で詳しく扱います。この章で書く Lua は、数行だけです。

## 12.1 設定ファイルの場所

Neovim を起動して、次のコマンドを実行してください。

```vim
:echo stdpath("config")
```

次のように表示されます（`<ユーザー名>` は Windows のユーザー名です）。

```
C:\Users\<ユーザー名>\AppData\Local\nvim
```

これが Neovim の**設定フォルダー**です。`init.lua` はこのフォルダーの直下に置きます。`stdpath()` は Neovim が使う標準のフォルダーを返す関数で、`"config"` のほかにも次のような種類があります。

| `stdpath()` の引数 | Windows での場所 | 中に置かれるもの |
|---|---|---|
| `"config"` | `~\AppData\Local\nvim` | `init.lua` などの設定ファイル。自分で書くもの |
| `"data"` | `~\AppData\Local\nvim-data` | プラグイン管理ツールが入れるプラグインなど（第18章） |
| `"state"` | `~\AppData\Local\nvim-data` | ShaDa ファイル（マークや履歴）、スワップファイル、取り消しの履歴 |
| `"cache"` | `~\AppData\Local\Temp\nvim-data` | 消してもよい一時的なデータ |

表の `~` はユーザーのホームフォルダー（`C:\Users\<ユーザー名>`）を表します。Windows では `"data"` と `"state"` が同じフォルダーになります。

自分で書くのは `"config"` のフォルダーだけです。ほかのフォルダーは Neovim やプラグインが使うので、中のファイルを手で編集することはまずありません。第11章で付けたファイルマーク（`'M` など）が次に起動しても残っていたのは、`"state"` のフォルダーにある ShaDa ファイルに保存されていたからです。

### 設定フォルダーと init.lua を作る

インストールした直後は、設定フォルダーがまだありません。PowerShell で次のコマンドを実行して、フォルダーを作り、`init.lua` を開きます。

```powershell
New-Item -ItemType Directory -Force "$env:LOCALAPPDATA\nvim"
nvim "$env:LOCALAPPDATA\nvim\init.lua"
```

`$env:LOCALAPPDATA` は `C:\Users\<ユーザー名>\AppData\Local` を表す環境変数です。`-Force` を付けているので、フォルダーがすでにあってもエラーになりません。

> **init.vim と init.lua**
> Neovim の設定ファイルは、Vimscript で書く `init.vim` でも構いません。古い記事では `init.vim` がよく使われています。本書は Lua で書くので `init.lua` を使います。同じフォルダーに `init.vim` と `init.lua` の両方を置くと、Neovim は起動時にエラー（`E5422`）を表示します。どちらか一方だけにしてください。

## 12.2 最小の init.lua

開いた `init.lua` に、次の内容を入力して保存してください。

```lua
-- 使わないプロバイダーを無効にする
vim.g.loaded_python3_provider = 0
vim.g.loaded_node_provider = 0
vim.g.loaded_perl_provider = 0
vim.g.loaded_ruby_provider = 0

-- 行番号を表示する
vim.o.number = true
```

1 行ずつ見ていきます。

- `--` から行末までは Lua のコメントです。C++ の `//` にあたります。
- `vim.g.loaded_python3_provider = 0` は、グローバル変数 `g:loaded_python3_provider` に `0` を入れます。`vim.g` は Vimscript のグローバル変数（`g:` で始まる変数）を Lua から読み書きするための入り口です。この変数が `0` だと、Neovim は Python で書かれたプラグインを動かすための仕組み（プロバイダー）を使わなくなります。残りの 3 行は、Node.js、Perl、Ruby のプロバイダーについて同じことをしています。
- `vim.o.number = true` は、`:set number` と同じ意味です。`vim.o` はオプションを読み書きするための入り口です。

第2章の `:checkhealth` では、これら 4 つのプロバイダーについて `WARNING` が出ていました。本書のプラグインはすべて Lua で書くので、どのプロバイダーも使いません。使わないと宣言しておけば、警告は出なくなります。

保存したら、Neovim を再起動します。第2章で紹介した `:restart` を使いましょう。

```vim
:w
:restart
```

`:restart` は、今開いているウィンドウやファイルの状態を保存してから Neovim を終了し、新しい Neovim を起動して元の状態に戻します。起動し直すと、行番号が表示されているはずです。設定ファイルが読まれたことは、次のコマンドでも確かめられます。

```vim
:echo $MYVIMRC
```

`C:\Users\<ユーザー名>\AppData\Local\nvim\init.lua` と表示されれば成功です。`$MYVIMRC` には、起動時に読み込んだ設定ファイルの場所が入ります。設定ファイルが無かった頃に実行すると、何も表示されません。

続けて、プロバイダーの状態を確かめます。

```vim
:checkhealth vim.provider
```

Node.js、Perl、Python 3、Ruby の項目が、次のような表示に変わっています。

```
Node.js provider (optional) ~
- Disabled (loaded_node_provider=0).

Perl provider (optional) ~
- Disabled (loaded_perl_provider=0).

Python 3 provider (optional) ~
- Disabled (loaded_python3_provider=0).

Ruby provider (optional) ~
- Disabled (loaded_ruby_provider=0).
```

`WARNING` ではなく、無効にしたという情報だけが表示されます。`Clipboard (optional)` の項目は第2章で見たときのままです。クリップボードの設定は第14章で扱います。

> **`= 1` ではなく `= 0`**
> 変数の名前は「loaded（読み込み済み）」なのに、無効にするには `0` を入れます。`1` を入れるとプロバイダーは無効にならず、`:checkhealth` に「`0` にしてください」というエラーが表示されます。Vim の古い習慣による名前なので、そういうものだと覚えてください。

## 12.3 設定を読み込み直す

`init.lua` を書き換えたら、読み込み直さないと変更は反映されません。方法は 2 つあります。

| 方法 | 動作 | 向いている場面 |
|---|---|---|
| `:restart`（`ZR`） | Neovim を再起動する。ウィンドウや開いていたファイルは元に戻る | ほとんどの場合 |
| `:source %` | 今編集しているファイルを、その場でもう一度実行する | オプションを 1 つ変えて、すぐ確かめたいとき |

`:source` は、ファイルの拡張子が `.lua` なら Lua として実行します。`%` は今のバッファのファイル名を表すので（第9章）、`init.lua` を編集しているときに `:source %` を実行すれば、その内容がすぐに反映されます。

ただし、`:source` は「同じファイルをもう一度実行する」だけです。第15章で書く autocmd（何かが起きたときに自動で実行する処理）のように、実行するたびに登録が増えるものは、`:source` を繰り返すと二重、三重に登録されてしまいます。迷ったら `:restart` を使いましょう。本書でもこれ以降、設定を書き換えたら `:restart` で確かめる前提で進めます。

`:restart` は内部で `:qall` を実行して終了します。保存していない変更があるバッファがあると、`:qall` と同じようにエラーになって再起動しません。先に `:w` か `:wall` で保存してください。キーで再起動したいときは、ノーマルモードで `ZR` を押します。

開いていたファイルを戻さず、まっさらな状態で起動し直したいときは `:restart!` を使います。0.12 の `:restart` は、この `:restart!` と同じ動作でした。

## 12.4 runtimepath：Neovim がファイルを探す場所

Neovim は、`init.lua` だけを読むわけではありません。C++ のファイルを開いたときの色分けも、`%` で対応する括弧へ飛ぶ機能も、Neovim に付属するファイルで実装されています。これらのファイルは、**runtimepath**（`'runtimepath'` オプション、省略形は `rtp`）に並んだフォルダーから探されます。

C++ で言えば、インクルードパスのようなものです。`#include <vector>` と書くと、コンパイラーはインクルードパスに並んだフォルダーを順に探します。Neovim も、ファイルの種類ごとに決まった名前のサブフォルダーを、runtimepath に並んだフォルダーから順に探します。

runtimepath の中身は、次のコマンドで 1 行ずつ表示できます。

```vim
:lua vim.print(vim.opt.runtimepath:get())
```

今はこの 1 行の意味がわからなくても構いません。`vim.print` は第17章で扱います。Windows で設定フォルダーを作った直後なら、おおまかに次の順で並んでいます。

| 順番 | フォルダー | 役割 |
|---|---|---|
| 1 | `~\AppData\Local\nvim` | 自分の設定（`stdpath("config")`） |
| 2 | システム全体の設定フォルダー | 管理者が置く設定。個人の PC では通常使わない |
| 3 | `~\AppData\Local\nvim-data\site` | 自分で入れたプラグイン用（`stdpath("data")` の `site`） |
| 4 | `$VIMRUNTIME` | Neovim に付属するファイル |
| 5 | 3 の `after` | 3 のあとで読みたいもの |
| 6 | 1 の `after`（`~\AppData\Local\nvim\after`） | 付属のファイルのあとで、自分の設定を上書きするもの |

`$VIMRUNTIME` は Neovim に付属するファイルが入っているフォルダーです。`:echo $VIMRUNTIME` で場所を確かめてみてください。winget でインストールしたなら、`C:\Program Files\Neovim\share\nvim\runtime` のような場所が表示されます。このフォルダーの中を見ると、次のようなサブフォルダーがあります。runtimepath のどのフォルダーでも、同じ名前のサブフォルダーが同じ役割を持ちます。

| サブフォルダー | 中のファイルの役割 | いつ読まれるか |
|---|---|---|
| `plugin/` | プラグイン本体 | 起動時に毎回 |
| `ftplugin/` | ファイルの種類（filetype）ごとの設定 | その種類のファイルを開いたとき |
| `indent/` | ファイルの種類ごとのインデントの規則 | その種類のファイルを開いたとき |
| `syntax/` | ファイルの種類ごとの色分けの規則 | その種類のファイルを開いたとき |
| `colors/` | カラースキーム | `:colorscheme` を実行したとき |
| `lua/` | Lua のモジュール | `require()` で呼ばれたとき（第17章） |
| `lsp/` | LSP サーバーの設定 | LSP を有効にしたとき（第20章） |
| `doc/` | ヘルプファイル | `:help` で探すとき（第31章） |

たとえば `$VIMRUNTIME\ftplugin\cpp.vim` は、C++ のファイルを開いたときに読まれ、コメントの書き方を `// ` にするなどの設定をしています。`$VIMRUNTIME\syntax\cpp.vim` は C++ の色分けの規則です。

自分の設定フォルダーも runtimepath の 1 番目にあるので、同じ名前のサブフォルダーを作れば、付属のファイルと同じ仕組みで読み込まれます。つまり、`init.lua` にすべてを書く必要はありません。C++ のファイルを開いたときだけの設定は `ftplugin/cpp.lua` に、起動時に毎回読む処理は `plugin/` に、というように置き場所で役割を分けられます。12.6 節で実際に `ftplugin` を作ります。

## 12.5 起動するときの読み込み順

Neovim が起動するときの処理は `:help startup` に詳しく書かれています。本書で関係する部分だけを抜き出すと、次の順になります。

1. 既定のキーマップと autocmd を設定する
2. filetype ごとの設定（ftplugin）とインデントの仕組みを有効にする
3. **自分の `init.lua` を実行する**
4. ファイルの種類を判定する仕組み（filetype の検出）を有効にする
5. 色分け（syntax）を有効にする
6. runtimepath の各フォルダーの `plugin/` にあるファイルを読む（`after` のフォルダーは除く）
7. パッケージ（`pack/*/start` に置いたプラグイン）の `plugin/` を読む
8. `after` のフォルダーの `plugin/` を読む
9. ShaDa ファイル（マークや履歴）を読む
10. ウィンドウを開き、コマンドラインで指定したファイルを読み込む
11. `VimEnter` イベントを発生させる

ポイントは 2 つです。

- 自分の `init.lua`（3）は、付属のプラグイン（6）より**先に**実行されます。そのため、12.2 節の `vim.g.loaded_python3_provider = 0` のように、プラグインが読まれる前に決めておきたい設定を `init.lua` に書けます。
- C++ のファイルを開いて ftplugin が読まれるのは、起動処理がすべて終わったあと（10 以降）です。ファイルを開くたびに、そのバッファに対して読まれます。

実際に何がどの順で読まれたかは、次のコマンドで確かめられます。

```vim
:scriptnames
```

読み込まれたファイルが、読まれた順に番号付きで並びます。自分の `init.lua` のほかに、`$VIMRUNTIME` の `ftplugin.vim`、`filetype.lua`、`syntax\syntax.vim`、`plugin\` 以下のファイル（`matchit.vim`、`editorconfig.lua`、`man.lua` など）が並んでいるはずです。第3章で `.editorconfig` が自動で読まれると説明しましたが、それを担当しているのが `plugin\editorconfig.lua` です。

C++ のファイルを開いてから `:scriptnames` をもう一度実行すると、`ftplugin\cpp.vim`、`ftplugin\c.vim`、`indent\cpp.vim`、`syntax\cpp.vim` などが末尾に増えています。

> **設定を読まずに起動する**
> 設定が原因で Neovim の動きがおかしいと感じたら、PowerShell で `nvim --clean` と起動してみてください。自分の `init.lua` も、自分の設定フォルダーも、ShaDa ファイルも使わずに、インストールした直後と同じ状態で起動します。付属のプラグインは読まれます。`--clean` で問題が起きなければ、原因は自分の設定にあるとわかります。設定のデバッグは第17章で詳しく扱います。

## 12.6 ftplugin と after：C++ のファイルだけに効く設定

C++ のファイルだけに効く設定を、実際に書いてみましょう。題材にするのは、コメントの行で `o` を押したときの動きです。

textkit のフォルダーで Neovim を起動し、`include\textkit\string_utils.h` を開きます。9 行目はコメントの行です。

```cpp
// 前後の空白（スペース、タブ、改行）を取り除いた部分文字列を返す。
```

`9G` で 9 行目に移動し、`o` を押してください。新しい行の先頭に、`// ` が自動で入力されます。コメントを続けて書くときには便利ですが、コメントの下にコードを書きたいときは、毎回 `// ` を消すことになります。ここでは、この動きを止める設定を書いてみます（便利だと感じる人は、この節の最後で設定を消して構いません）。`<Esc>` を押し、`u` で元に戻しておきます。

この動きは、`'formatoptions'` オプションの `o` というフラグで決まっています。

```vim
:verbose set formatoptions?
```

次のように表示されます。

```
  formatoptions=jcroql
        Last set from C:\Program Files\Neovim\share\nvim\runtime\ftplugin\c.vim line 24
```

`Last set from` の行は、そのオプションを最後に設定したファイルと行です（`C:\Program Files\Neovim` の部分は、インストールした場所によって変わります）。C++ のファイルを開くと `ftplugin\cpp.vim` が読まれ、その中から C 言語用の `ftplugin\c.vim` が読まれます。`c.vim` の 24 行目にある `setlocal fo-=t fo+=croql` が、`o` を含むいくつかのフラグを加えていることがわかります。`:verbose` は、設定が効かないときの原因探しにとても役立ちます。

### ftplugin/cpp.lua に書いてみる

設定フォルダーに `ftplugin` フォルダーを作り、`cpp.lua` を置きます。PowerShell で次のように実行します。

```powershell
New-Item -ItemType Directory -Force "$env:LOCALAPPDATA\nvim\ftplugin"
nvim "$env:LOCALAPPDATA\nvim\ftplugin\cpp.lua"
```

次の 1 行を書いて保存します。

```lua
-- C++ のファイルでは、o や O でコメントの記号を自動で入れない
vim.opt_local.formatoptions:remove("o")
```

`vim.opt_local` は、今のバッファだけのオプション（`:setlocal`）を操作する入り口です。`formatoptions:remove("o")` は、`:setlocal formatoptions-=o` と同じ意味です。書き方の詳しい説明は第14章で行います。

`:restart` してから `string_utils.h` の 9 行目で `o` を押してみてください。残念ながら、まだ `// ` が入ります。`:verbose set formatoptions?` を実行すると、最後に設定したのは相変わらず `c.vim` の 24 行目です。

原因は読み込み順です。C++ のファイルを開くと、Neovim は runtimepath のフォルダーを順に見て、`ftplugin/cpp.vim` や `ftplugin/cpp.lua` という名前のファイルを探して読みます。自分の設定フォルダーは runtimepath の 1 番目なので、自分の `ftplugin\cpp.lua` が**先に**読まれ、そのあとで `$VIMRUNTIME\ftplugin\cpp.vim` と `c.vim` が読まれます。`o` を取り除いたあとで、`c.vim` が `o` を加え直しているのです。

### after/ftplugin/cpp.lua に移す

付属の設定のあとで上書きしたいときは、`after` フォルダーを使います。12.4 節の表のとおり、自分の設定フォルダーの `after` は runtimepath の最後にあるので、付属の ftplugin より**あとに**読まれます。

PowerShell で、作ったファイルを `after\ftplugin` に移します。

```powershell
New-Item -ItemType Directory -Force "$env:LOCALAPPDATA\nvim\after\ftplugin"
Move-Item "$env:LOCALAPPDATA\nvim\ftplugin\cpp.lua" "$env:LOCALAPPDATA\nvim\after\ftplugin\cpp.lua"
Remove-Item "$env:LOCALAPPDATA\nvim\ftplugin"
```

最後の行は、空になった `ftplugin` フォルダーを消しています。Neovim で `:restart` して、もう一度試してみましょう。今度は `o` を押しても `// ` が入りません。`:verbose set formatoptions?` を実行すると、`formatoptions` から `o` が消え、`Last set from` が自分の `after\ftplugin\cpp.lua` になっています（`Lua` で設定されたオプションは、行番号の代わりに `(run Nvim with -V1 for more details)` と表示されます）。

C++ 以外のファイルでは、この設定は効きません。`CMakeLists.txt` を開いて `:set formatoptions?` を実行すると、C++ のファイルとは違う値になっているはずです。ftplugin は、そのファイルの種類のバッファにだけ設定を適用します。

> **ftplugin を書く場所の決め方**
> `:help ftplugin-overrule` には、付属の ftplugin の動きを変える方法が 3 つ書かれています。本書では次のように使い分けます。
> - 付属の ftplugin が設定しないことを足すだけなら `ftplugin/` でも動きますが、迷ったら `after/ftplugin/` に置きます。付属のファイルのあとに読まれるので、上書きされる心配がありません。
> - 付属の ftplugin をまるごと置き換えることもできますが、Neovim を更新したときに付属のファイルの改良を取り込めなくなるので、本書では使いません。

設定ファイルの構成は、ここまでで次のようになりました。

```
~\AppData\Local\nvim\
├── init.lua                … 起動時に実行される設定
└── after\
    └── ftplugin\
        └── cpp.lua         … C++ のファイルを開いたときの設定（付属の設定のあと）
```

`after\ftplugin\cpp.lua` には、第14章で C++ 用のインデントや折りたたみの設定を書き足していきます。

## 12.7 NVIM_APPNAME：別の設定を試す

設定を大きく書き換えるとき、今の設定を壊さずに別の設定を試したいことがあります。たとえば、ネットで見つけた設定をそのまま試してみたいときです。そういうときは、環境変数 `NVIM_APPNAME` を使います。

PowerShell で次のように実行してください。

```powershell
$env:NVIM_APPNAME = "nvim-test"
nvim
```

起動した Neovim で `:echo stdpath("config")` を実行すると、次のように表示されます。

```
C:\Users\<ユーザー名>\AppData\Local\nvim-test
```

`NVIM_APPNAME` を設定すると、Neovim は `nvim` の代わりにその名前のフォルダーを使います。設定フォルダーだけでなく、`stdpath("data")` などのフォルダーも別になるので、プラグインや ShaDa ファイルも今の環境と混ざりません。`nvim-test` のフォルダーはまだ空なので、行番号の表示されない、設定の無い Neovim が起動しています。

試し終わったら Neovim を閉じ、PowerShell で環境変数を消します。

```powershell
Remove-Item Env:NVIM_APPNAME
```

`$env:` で設定した環境変数は、その PowerShell のウィンドウの中だけで有効です。新しく開いた PowerShell では、最初から普段の設定で起動します。

> **プロジェクトごとの設定（exrc）**
> `'exrc'` オプションを有効にすると、Neovim を起動したフォルダーとその親のフォルダーにある `.nvim.lua` も読み込むようになります。プロジェクトごとに設定を変えたいときに使えます。ただし、他人のリポジトリーに置かれた `.nvim.lua` は、任意の Lua コードを実行できてしまいます。そのため Neovim は、初めて見るファイルを実行する前に内容を確認するよう求め、`:trust` で信頼したファイルだけを実行します。インデントの幅などを揃えるだけなら、第3章の `.editorconfig` で十分です。本書では `exrc` は使いません。

## まとめ

- 設定ファイル `init.lua` は `stdpath("config")`、Windows では `~\AppData\Local\nvim` に置きます。読み込まれたかどうかは `:echo $MYVIMRC` で確かめられます。
- `vim.g.loaded_python3_provider = 0` などで、使わないプロバイダーを無効にしました。`:checkhealth vim.provider` の警告が消えます。
- 設定を書き換えたら `:restart`（`ZR`）で読み込み直します。`:source %` は手軽ですが、autocmd などが二重に登録されることがあります。
- Neovim は runtimepath に並んだフォルダーから、`plugin/`、`ftplugin/`、`syntax/` などのサブフォルダーを探して読みます。自分の設定フォルダーは先頭、その `after` は最後にあります。
- 自分の `init.lua` は付属のプラグインより先に実行されます。`:scriptnames` で読み込まれたファイルを確かめられます。
- 付属の ftplugin の設定を上書きするには、`after/ftplugin/` にファイルを置きます。`:verbose set {オプション}?` で、どこで設定されたかを調べられます。
- 環境変数 `NVIM_APPNAME` を使うと、今の設定と混ざらない別の環境で Neovim を起動できます。

## 練習問題

1. `init.lua` に `vim.o.relativenumber = true` を書き足し、`:restart` で読み込み直してください。行番号の表示はどう変わりましたか。（`relativenumber` は第14章で扱います。試したら、この行は消しておいて構いません）
2. Markdown のファイル（`.md`）を開いたときだけ行番号を表示しないようにするには、どのファイルにどう書けばよいでしょうか。
3. `:verbose set shiftwidth?` を `string_utils.h` で実行してください。`shiftwidth` を最後に設定したのはどこでしたか。
4. `nvim --clean` で起動したときと、普段どおり起動したときで、`:scriptnames` の内容はどう違いますか。
5. `stdpath("data")` の場所を `:echo` で表示してください。`NVIM_APPNAME` に `nvim-test` を設定して起動したときは、どこになりますか。

（答えの例：1. カーソルのある行は行番号、それ以外の行はカーソルからの距離が表示される。`number` と両方を有効にしているため／2. `~\AppData\Local\nvim\after\ftplugin\markdown.lua` に `vim.opt_local.number = false` と書く。`markdown` は `.md` のファイルの filetype で、`:set filetype?` で確かめられる／3. textkit の `.editorconfig` を読んだ `editorconfig` の処理（`Last set from` に `editorconfig.lua` などが表示される。`indent_size = 4` がここで反映されている）／4. `--clean` では自分の `init.lua` と `after\ftplugin\cpp.lua` が並ばない。付属のプラグインは同じように読まれる／5. 普段は `C:\Users\<ユーザー名>\AppData\Local\nvim-data`、`NVIM_APPNAME=nvim-test` のときは `C:\Users\<ユーザー名>\AppData\Local\nvim-test-data`）

## 参照した情報源

- `:help config`、`:help init.lua`、`:help $MYVIMRC`、`:help E5422`（設定ファイル）
- `:help stdpath()`、`:help base-directories`、`:help standard-path`、`:help $NVIM_APPNAME`（標準のフォルダー）
- `:help startup`、`:help load-plugins`、`:help --clean`、`:help :scriptnames`（起動時の処理）
- `:help 'runtimepath'`、`:help after-directory`、`:help $VIMRUNTIME`（runtimepath）
- `:help ftplugin`、`:help ftplugin-overrule`、`:help 'formatoptions'`、`:help fo-table`、`:help :verbose`、`:help vim.opt_local`、`:help vim.opt:remove()`（filetype ごとの設定）
- `:help :source`、`:help :restart`、`:help ZR`（読み込み直し）
- `:help provider`、`:help g:loaded_python3_provider`、`:help :checkhealth`（プロバイダー）
- `:help 'exrc'`、`:help trust`、`:help editorconfig`（プロジェクトごとの設定）
- Neovim v0.13.0 のソースの `runtime/ftplugin.vim`、`runtime/ftplugin/cpp.vim`、`runtime/ftplugin/c.vim`（ftplugin の探し方と `formatoptions` の設定）、`runtime/lua/vim/provider/health.lua`（`Disabled` の表示）、`src/nvim/eval.c`（Lua で設定したオプションの `:verbose` 表示）
- `:help news-0.12.txt`（`exrc` が親フォルダーも探すようになった点、信頼の確認の変更）
