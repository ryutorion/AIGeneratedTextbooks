# 付録D Windowsでのトラブルシューティング

> **この付録のねらい**：Windows で Neovim を使うときにつまずきやすい点を、症状から引けるようにまとめます。各章の「うまく動かないとき」の表から Windows に関係するものを集め、場面ごとに並べ直しました。

表の「章」の列は、その話題をくわしく説明した章です。「なし」のものは本文では扱わず、この付録で補ったものです。

## D.1 困ったときの手順

何がおかしいのか見当がつかないときは、次の順に確かめます。たいていは 1 か 2 で原因がわかります。

1. **ターミナルを開き直す**：何かをインストールしたり PATH を変えたりした直後なら、まず Windows Terminal のタブを閉じて開き直し、Neovim も起動し直します。PATH の変更は、新しく起動したプログラムにしか届きません（第2章）。
2. **`:checkhealth` を実行する**：Neovim 本体、クリップボード、LSP、Tree-sitter、プラグインの状態をまとめて調べます。`:checkhealth vim.lsp` のように、名前を付けて一部だけ調べることもできます（第2章、第31章）。
3. **`:messages` を読む**：起動時に一瞬出て消えたエラーも、ここに残っています。エラーは最初の行から読みます（第17章）。
4. **`nvim --clean` で切り分ける**：自分の設定もプラグインも読まずに起動します。これで直るなら原因は設定の側です。`require` を半分ずつコメントにして絞り込みます（第17章）。
5. **再現の手順を作る**：直らないときは、最小の設定ファイル `repro.lua` を作り、`nvim --clean -S repro.lua` で再現させてから、プラグインや Neovim の Issues で探したり報告したりします（第44章）。

## D.2 インストールと PATH

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `nvim` が「認識されていません」と出る | PATH に `nvim.exe` のフォルダーが入っていないか、インストールの前に開いたターミナルを使っている。ターミナルを開き直す。zip 版なら `bin` フォルダーをユーザーの PATH に加えたかを確かめる | 2 |
| 起動時に `VCRUNTIME140.dll` が見つからないと出る | Visual C++ 再頒布可能パッケージが入っていない。Microsoft のページから x64 版を入れる | 2 |
| `nvim --version` が、上げる前の版のまま | 別の場所の `nvim.exe` が先に見つかっている。PowerShell で `Get-Command nvim -All` を実行し、どこにあるかを確かめる | 44 |
| ユーザーの PATH に、システムの PATH が二重に入ってしまった | `$env:Path` を丸ごと書き戻した。ユーザーの PATH は `[Environment]::GetEnvironmentVariable("Path", "User")` で読んでから書き戻す | 2 |
| ツールを入れたのに、Neovim からは見つからないと出る | Neovim が、PATH を変える前に起動したままになっている。ターミナルと Neovim を両方とも起動し直す。PowerShell で `where.exe ツールの名前` を実行して、見つかるかを先に確かめる | 19, 39 |
| `clangd` や `clang-format` の版が思っていたものと違う | Visual Studio の［Windows 用 C++ Clang ツール］と LLVM の公式版の両方が入っていて、PATH の先にあるほうが使われている。`where.exe clangd` で確かめる | 20 |

本書で winget を使って入れたものを挙げておきます。入れ直すときの参考にしてください。

| 入れるもの | コマンド | 章 |
|---|---|---|
| Neovim | `winget install Neovim.Neovim` | 2 |
| Nerd Font | `winget install DEVCOM.JetBrainsMonoNerdFont` | 2 |
| ripgrep | `winget install BurntSushi.ripgrep.MSVC` | 10 |
| Universal Ctags | `winget install UniversalCtags.Ctags` | 11 |
| Git | `winget install --id Git.Git -e --source winget` | 18 |
| LLVM（clangd、clang-format、clang-cl） | `winget install --id LLVM.LLVM -e` | 20 |
| fd | `winget install sharkdp.fd` | 22 |
| lua-language-server | `winget install -e --id LuaLS.lua-language-server` | 39 |

`tree-sitter.exe`（第19章）と `zenhan.exe`（第15章）は winget では入れず、`C:\Users\<ユーザー名>\bin` に置いて、そのフォルダーを PATH に加えました。LLVM も、インストーラーが PATH を加えないので、`C:\Program Files\LLVM\bin` を自分で加えます（第20章）。

## D.3 フォルダーの場所

Neovim が使うフォルダーは、`stdpath()` で調べられます。Windows では次の場所です（`:help base-directories`）。

| 種類 | Windows での場所 | 中にあるもの | 章 |
|---|---|---|---|
| `config` | `~\AppData\Local\nvim` | `init.lua` などの自分の設定、`lazy-lock.json` | 12 |
| `data` | `~\AppData\Local\nvim-data` | lazy.nvim が入れたプラグイン（`lazy` フォルダー）、Tree-sitter のパーサー（`site` フォルダー） | 12, 18, 19 |
| `state` | `~\AppData\Local\nvim-data` | ShaDa ファイル（マークや履歴）、スワップファイル、取り消しの履歴 | 12 |
| `cache` | `~\AppData\Local\Temp\nvim-data` | 消してもよい一時的なデータ | 12 |
| `log` | `~\AppData\Local\nvim-data\logs` | Neovim のログ | なし |

`data` と `state` は同じフォルダーです。プラグインを入れ直したいときは、Neovim を終了してから `nvim-data` の中の `lazy` フォルダーの名前を変えて（たとえば `lazy.old`）起動すると、lazy.nvim が `lazy-lock.json` の版で入れ直します。うまくいったら古いフォルダーを消します。

設定を大きく書き換える前に別の設定を試したいときは、`$env:NVIM_APPNAME = "nvim-test"` を設定してから起動すると、`~\AppData\Local\nvim-test` が設定のフォルダーになり、今の設定には触れずに済みます（第12章）。

## D.4 Windows Terminal の表示とキー

| 症状 | 原因と対処 | 章 |
|---|---|---|
| アイコンが四角（豆腐）や `?` になる | Windows Terminal のフォントが Nerd Font になっていない。［設定］→［プロファイル］→［既定値］→［外観］で JetBrainsMono Nerd Font を選ぶ | 2, 21, 22, 24 |
| `Ctrl+V` で矩形選択が始まらず、貼り付けになる | Windows Terminal が `Ctrl+V` を使っている。`settings.json` の `actions` に `{ "id": null, "keys": "ctrl+v" }` を加える | 2 |
| `<C-space>` で補完が出ない | Windows Terminal がそのキーをほかの機能に割り当てている。［設定］→［操作］で `Ctrl+Space` を確かめる | 21 |
| `<F10>` などのデバッグのキーが効かない | ターミナルや Windows がそのキーを使っている。本書の `<leader>dn` などのキーを使う | 24 |
| `Ctrl+C` でコピーされる | 文字を選んでいるときだけ、Windows Terminal がコピーとして使う。選んでいなければ Neovim に届くので、そのままでよい | 2 |
| ターミナルの中で `<Esc>` がすぐ効かない | 本書の設定の `<Esc><Esc>` のキーマップが、2 回目を待っている。少し待つ | 25 |

## D.5 クリップボード・貼り付け・IME

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `"+y` や `"+p` が効かない | `:checkhealth vim.provider` のクリップボードの項目を見る。Neovim は `win32yank.exe` があればそれを、なければ `clip.exe` と PowerShell を使う | 2, 7 |
| `dd` するたびに、ほかのアプリでコピーしたものが消える | `clipboard=unnamedplus` にしているため。削除もクリップボードに入る。困るなら `"_d` でブラックホールレジスタに消すか、設定を外す | 7, 14 |
| 貼り付けるとインデントが崩れる | `"+p` ではなく、挿入モードで文字を打ち込む形になっている。Windows Terminal の `Ctrl+Shift+V` はブラケットペーストで届くので、自動インデントがかからない | 7 |
| ノーマルモードに戻っても日本語入力がオンのまま | ターミナルの Neovim は IME を操作できない。`zenhan.exe` を `~\bin` に置き、`InsertLeave` の autocmd で `zenhan 0` を実行する。置き場所が違うと何も起きない | 15 |

## D.6 シェルと外部コマンドの出力

Neovim は、`:!` や `:make`、`:grep` の外部コマンドを、`shell` オプションのシェルで実行します。Windows の既定は `cmd.exe` です。本書では `shell` は変えず、`:terminal` を開くときだけ PowerShell を指定しました（第25章）。`shell` を PowerShell に変えるときは、`shellcmdflag`、`shellpipe` なども合わせて変える必要があります（`:help shell-powershell`）。

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `:!dir` などで PowerShell のコマンドが使えない | `:!` は `cmd.exe` で動く。PowerShell のコマンドは `:!powershell -NoProfile -Command "…"` のように呼ぶか、`:terminal` を使う | 9, 25 |
| MSVC のメッセージが文字化けする | MSVC は日本語の Windows では Shift_JIS（CP932）でメッセージを出す。`makeencoding=char` にするか、`vim.env.VSLANG = "1033"` で英語にする | 23, 33 |
| clang-cl のメッセージの一部が化ける | clang-cl はエラーの行のソースをそのまま出すので、日本語のコメントの行だけ文字コードが違う。clang-cl を主に使うならプリセットの `encoding` を空にする | 33 |
| 自分で作ったコンソールのプログラムの日本語が化ける | ソースを `/utf-8` でコンパイルしていないか、`SetConsoleOutputCP()` を呼んでいない | 43 |
| 行の終わりに `^M` が表示される | 改行コードの CRLF と LF が混ざったファイル。Windows の既定の `fileformats` は `dos,unix` で、LF だけの行が 1 つでもあると `unix` として読むため、残りの行の CR が見える。`:e ++ff=dos` で読み直すと消える。そろえたいなら `:set fileformat=dos`（または `unix`）にして保存する | なし |

## D.7 Developer PowerShell と 32 ビット・64 ビット

C++ のツール（`cl.exe`、Visual Studio に付属の CMake と Ninja）は、Developer PowerShell for VS 2026 の中でしか見つかりません。Neovim からビルドするときは、**Developer PowerShell から `nvim` を起動**します。そうすると、Neovim の中から動かすコマンドも、`:terminal` も、同じ環境を受け継ぎます（第20章、第23章）。

ここで 1 つ注意があります。スタートメニューから開く Developer PowerShell は、何も指定しないと **32 ビット（x86）向け**のコンパイラーを使います。第20章から第23章までの手順でビルドした `textkit_demo.exe` も、32 ビットで作られていたかもしれません。プログラムとしては問題なく動きますが、第42章で Neovim（64 ビット）から読み込む DLL は 64 ビットで作る必要があります。

今の環境がどちらかは、`cl` をそのまま実行すると表示される 1 行目の最後でわかります。`for x86` なら 32 ビット、`for x64` なら 64 ビットです。

64 ビットの環境を作るには、PowerShell で次を実行します（第42章）。

```powershell
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
```

毎回打つのが手間なら、`notepad $PROFILE` で PowerShell のプロファイルを開き、この 2 行を `function vsdev64 { … }` という関数にしておくと、`vsdev64` だけで済みます（第42章の練習問題）。32 ビットで configure したことのあるビルドフォルダーは、`cmake --preset release --fresh` のように `--fresh` を付けて configure し直します。

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `:make` で `'cmake' は、内部コマンドまたは外部コマンド…として認識されていません` と出る | Neovim を Developer PowerShell 以外から起動している | 23 |
| `cxxkit: cmake が見つかりません` と出る | 同じく、Developer PowerShell から起動していない | 33 |
| `:Lazy build telescope-fzf-native.nvim` で `cmake` が見つからない | 同じく、Developer PowerShell から起動していない | 22 |
| `ffi.load()` で「有効な Win32 アプリケーションではありません」と出る | DLL が 32 ビットで作られている。`cl` が `for x64` と出る環境で `--fresh` を付けて configure し直す | 42 |
| `ffi.load()` で「指定されたモジュールが見つかりません」と出る | DLL のパスが違うか、DLL が使うランタイムの DLL が見つからない。Debug でビルドしていれば `release` でビルドし直す | 42 |

## D.8 C++ のツール

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `<string>` のような標準ヘッダーが見つからないと clangd が言う | clangd が MSVC の標準ライブラリの場所を見つけられていない。Developer PowerShell から `nvim` を起動して試す。LLVM が古いと新しい MSVC に対応していないことがあるので、LLVM を更新する | 20 |
| 自分のヘッダーが見つからないと clangd が言う | `compile_commands.json` が無い。Ninja のジェネレーターで configure して作る。Visual Studio のソリューションを作るジェネレーターでは作られない | 20 |
| clangd のエラーが急に増えた | `.clangd` の `CompilationDatabase` の場所と、実際のビルドフォルダーが合っていない。確かめてから `:lsp restart` する | 23 |
| `clang-debug` の configure で、コンパイラーが見つからない | `clang-cl` が PATH に無い。`C:\Program Files\LLVM\bin` を PATH に加える | 20, 23 |
| Tree-sitter のパーサーのコンパイルでエラーになる | C コンパイラーが見つからない。Visual Studio Installer で［C++ によるデスクトップ開発］を入れる。`tree-sitter` コマンドは MSVC を自動で探すので、Developer PowerShell からの起動は要らない | 19 |
| `:TSLog` に `tree-sitter` が見つからないと出る | `tree-sitter.exe` のフォルダーが PATH に無い。`tree-sitter --version` で確かめ、Neovim も起動し直す | 19 |
| `<F5>` で ``Executable `…codelldb.exe` not found`` と出る | codelldb のパスが違う。`:checkhealth dap` と `Test-Path` で確かめる | 24 |
| ブレークポイントで止まらない、変数が見えない | Release でビルドしている。`debug` のプリセットでビルドし直す | 24 |
| `dumpbin` が見つからない | Developer PowerShell の外で実行している | 42 |

## D.9 Git とプラグインのダウンロード

| 症状 | 原因と対処 | 章 |
|---|---|---|
| 起動すると `Failed to clone lazy.nvim:` と出て終わる | Git が無いか、ネットワークにつながらない。`git --version` を確かめる | 18 |
| 会社のネットワークで clone できない | プロキシーを通す必要がある。管理者にアドレスを聞き、`git config --global http.proxy http://アドレス:ポート` を設定する | 18 |
| インストールが途中で止まる、とても遅い | ウイルス対策ソフトが、clone したファイルを 1 つずつ調べている。しばらく待ってから `:Lazy` で `I` を押し直す | 18 |
| blink.cmp が、ファジーマッチの部品について警告を出す | 作り済みの部品のダウンロードに失敗し、Lua の実装に切り替わった。補完は使える。プロキシーやセキュリティーソフトが原因のことがある | 21 |
| `git push` でサインインの画面が出ない | Git for Windows の資格情報の管理が使われていない。`git config --global credential.helper` が `manager` かを確かめる | 41 |

## D.10 パスの書き方

Windows のパスは `\` で区切りますが、Neovim の中では `/` も使えます。本書では、Lua のコードの中では `/` で書くか、`vim.fs.joinpath()` でつなぎ、外から来たパスは `vim.fs.normalize()` でそろえました（第27章）。こうしておくと、同じコードが Linux でも動きます。

| 症状 | 原因と対処 | 章 |
|---|---|---|
| Lua の文字列に書いたパスがおかしくなる | `"C:\new"` の `\n` が改行として読まれた。`/` で書くか、`"C:\\new"` と `\` を重ねるか、`[[C:\new]]` のように長い文字列で書く | なし |
| 2 つのパスを比べると、同じ場所なのに違うと判定される | `vim.fs` の関数が返すパス（`/` 区切り）と、`nvim_buf_get_name()` が返すバッファの名前（`\` 区切り）を比べている。両方を `vim.fs.normalize()` に通してから比べる | 27 |
| GitHub Actions の Linux だけテストが失敗する | パスの区切りを `\` と決めつけているか、ファイル名の大文字と小文字を区別していない | 41 |
| PowerShell で、パイプのアドレスを渡すと引用符が必要になる | `\\.\pipe\demo` のように書いた。`//./pipe/demo` のように `/` で書くと、引用符が要らない | 43 |

## D.11 ファイルが使用中で消せない、置き換えられない

Windows では、プログラムが開いているファイルや、読み込んでいる DLL は、消したり上書きしたりできません。

| 症状 | 原因と対処 | 章 |
|---|---|---|
| ビルドで `LNK1104: ファイル 'textkit_c.dll' を開くことができません` と出る | Neovim が、ビルドの出力の DLL を直接読み込んでいる。`:restart` してからビルドする | 42 |
| DLL をビルドし直しても、動きが変わらない | 一度読み込んだ DLL は、Neovim を終わるまで替わらない。`:restart` する | 42 |
| 古い DLL の写しを消そうとすると失敗する | 今読み込んでいる写しは Windows が使用中にしている。失敗は無視してよい | 42 |
| `:CxxBuildStop` のあと、すぐにビルドすると失敗する | 止めたのは `cmake` のプロセスで、Ninja やコンパイラーが残っていることがある。少し待つ | 33 |

## D.12 名前つきパイプとリモート操作

Windows では、Neovim の RPC のサーバーは名前つきパイプで待ち受けます。今の Neovim のアドレスは `:echo v:servername` で表示できます（第43章）。

| 症状 | 原因と対処 | 章 |
|---|---|---|
| `--remote-send` などが届かない | アドレスの書き間違い。`nvim --listen //./pipe/demo` で起動したなら、同じ文字列を `--server` に渡す | 43 |
| `$env:NVIM` が空になっている | `NVIM` 環境変数が入るのは、Neovim の `:terminal` の中で動くプログラムだけ。外の PowerShell からは `--server` でアドレスを渡す | 43 |
| 自作のクライアントで `パイプを開けませんでした` と出る | そのアドレスの Neovim が動いていない。`:echo v:servername` で確かめる | 43 |

## D.13 スワップファイルの警告

Neovim は、編集中の内容をスワップファイル（`state` のフォルダーの中）に書き出しています。同じファイルのスワップファイルがすでにあると、開くときに警告が出ます。

- **別の Neovim がそのファイルを開いているとき**：0.13 の既定の autocmd が警告を飛ばし、「Ignoring swapfile…」というメッセージだけを出して開きます（`:help default-autocmds`）。2 つの Neovim で同じファイルを書き換えないように気をつけます。
- **前の Neovim が落ちたあと**：どうするかを選ぶ画面が出ます。落ちる前の変更を取り戻したいときは `R`（Recover）を、要らなければ `D`（Delete it）を押します。迷ったら、まず `O`（Open Read-Only）で読み取り専用で開き、中身を見てから決めます。

## D.14 Neovim を更新したとき

| 症状 | 原因と対処 | 章 |
|---|---|---|
| 版を上げたら、起動時にエラーが出る | 自分の設定が、消された機能や変わった機能を使っている。`:help news` の BREAKING CHANGES と REMOVED FEATURES を確かめる | 44 |
| 版を上げたら、プラグインがエラーを出す | プラグインが新しい版に対応していない。`:Lazy update` で更新するか、急ぐときは前の版の Neovim に戻す。`lazy-lock.json` を Git で記録していれば、プラグインも前の版に戻せる | 18, 44 |
| 古くなった機能を使っていないか知りたい | ふだん使う機能を一通り動かしてから、`:checkhealth vim.deprecated` を実行する | 44 |

## 参照した情報源

- `:help base-directories`、`:help stdpath()`（Windows でのフォルダーの場所。`data` と `state` が同じ場所であること、`log` の場所）
- `:help $NVIM_APPNAME`
- `:help clipboard-tool`、`:help quoteplus`、`:help 'clipboard'`、`:help bracketed-paste-mode`
- `:help 'shell'`、`:help shell-powershell`（Windows の既定のシェルが `cmd.exe` であること、PowerShell に変えるときの設定）、`:help 'makeencoding'`
- `:help 'fileformats'`（Windows の既定が `dos,unix` であること、改行コードの判定の順番）、`:help 'fileformat'`、`:help ++ff`
- `:help default-autocmds`（`nvim.swapfile`：動いている Neovim のスワップファイルを無視する）、`:help 'swapfile'`、`:help SwapExists`
- `:help v:servername`、`:help --listen`、`:help api-fast`
- `:help :checkhealth`、`:help :restart`、`:help news`
- `:help vim.fs.joinpath()`、`:help vim.fs.normalize()`
- 本書の第2章、第7章、第9章、第12章、第15章、第18章〜第25章、第33章、第39章、第41章〜第44章の「うまく動かないとき」と本文
- Microsoft のドキュメント「Visual Studio Developer Command Prompt and Developer PowerShell」（既定のアーキテクチャーが x86 であること、`Launch-VsDevShell.ps1` の引数）
