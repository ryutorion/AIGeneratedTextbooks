# 付録C よく使うAPIリファレンス

> **この付録のねらい**：本書のプラグインと設定で使った関数を、目的ごとに引けるようにします。

ここに載せたのは、本書で使った関数とその引数の並びだけです。引数の細かい意味や戻り値は、表の関数名でそのまま `:help` を引いてください。たとえば `:help nvim_buf_set_lines()` や `:help vim.fs.root()` です。名前の最後に `()` を付けると、関数の説明に直接飛べます。

引数の並びは、Neovim 0.13 のヘルプの書き方そのままです。`{opts}` のような波括弧は引数の名前で、`?` の付いた引数や、末尾のテーブルの引数は省略できます。

「章」の列は、その関数を初めて使った章です。「なし」のものは本文では使っていませんが、近い関数と一緒に覚えておくと便利なので載せました。

## C.1 読むときの約束

### 3 つの入口

| 入口 | 中身 | 例 | 章 |
|---|---|---|---|
| `vim.api.nvim_*` | C で書かれた API。名前と引数がヘルプに正確に決まっている | `vim.api.nvim_buf_get_lines(0, 0, -1, false)` | 16 |
| `vim.fn.*` | Vimscript の関数を Lua から呼ぶ | `vim.fn.expand("%:p")` | 16 |
| `vim.cmd` | Ex コマンドを実行する | `vim.cmd("botright 12split")`、`vim.cmd.copen()` | 16 |
| `vim.*`（そのほか） | Lua で書かれた便利な関数 | `vim.fs.joinpath()`、`vim.system()` | 16 |

### 番号の数え方

API によって、行と列を 0 から数えるか 1 から数えるかが違います。間違えると 1 行ずれます（`:help api-indexing`）。

| 関数 | 行 | 列 | 範囲の終わり |
|---|---|---|---|
| `nvim_buf_get_lines()`、`nvim_buf_set_lines()` | 0 から | なし | 含まない。`-1` は最後の行の次 |
| `nvim_buf_set_extmark()`、`nvim_buf_get_text()` | 0 から | 0 から（バイト） | 含まない |
| `nvim_win_get_cursor()`、`nvim_win_set_cursor()` | 1 から | 0 から（バイト） | なし |
| `nvim_buf_get_mark()` | 1 から | 0 から（バイト） | なし |
| `vim.fn.line()`、`vim.fn.col()` | 1 から | 1 から（バイト） | なし |
| Tree-sitter のノード（`node:range()`） | 0 から | 0 から（バイト） | 含まない |
| LSP の位置（`Position`） | 0 から | 0 から（文字コードの単位はサーバーと決める） | 含まない |

### よく出てくる引数

- **`{buf}`、`{win}`**：バッファやウィンドウの番号です。`0` は「今のバッファ」「今のウィンドウ」です。
- **`{opts}`**：名前付きの引数をまとめたテーブルです。使わないときは `{}` を渡します。
- **`{ns_id}`**：`nvim_create_namespace()` で作った名前空間の番号です。extmark やハイライトを、自分の分だけまとめて消すのに使います。

## C.2 バッファ

| 関数 | 何をするか | 章 |
|---|---|---|
| `nvim_get_current_buf()` | 今のバッファの番号を返す | 16 |
| `nvim_list_bufs()` | すべてのバッファの番号を返す | 34 |
| `nvim_create_buf({listed}, {scratch})` | 新しいバッファを作る。`(false, true)` で一時的なバッファ | 28 |
| `nvim_buf_get_lines({buf}, {start}, {end}, {strict_indexing})` | 行を文字列の配列で読む | 16 |
| `nvim_buf_set_lines({buf}, {start}, {end}, {strict_indexing}, {lines})` | 行を置き換える。`start` と `end` を同じにすると挿入 | 16 |
| `nvim_buf_get_text({buf}, {start_row}, {start_col}, {end_row}, {end_col}, {opts})` | 行の途中から途中までを読む | 37 |
| `nvim_buf_set_text({buf}, {start_row}, {start_col}, {end_row}, {end_col}, {text})` | 行の途中から途中までを置き換える | なし |
| `nvim_buf_line_count({buf})` | 行の数を返す | 16 |
| `nvim_buf_get_name({buf})` | ファイルのフルパスを返す。名前が無ければ空の文字列 | 16 |
| `nvim_buf_get_changedtick({buf})` | 変更のたびに増える数を返す。前回から変わったかを調べる | 30 |
| `nvim_buf_get_mark({buf}, {name})` | マークの位置を返す（`"<"` で選択の始まり） | 25 |
| `nvim_buf_is_valid({buf})` | バッファがまだあるかを調べる。非同期の処理から戻ったときに使う | 30 |
| `nvim_buf_is_loaded({buf})` | バッファの中身が読み込まれているかを調べる | 34 |
| `nvim_buf_call({buf}, {fn})` | 一時的にそのバッファを今のバッファにして、関数を実行する | 35 |

## C.3 ウィンドウとカーソル

| 関数 | 何をするか | 章 |
|---|---|---|
| `nvim_get_current_win()` | 今のウィンドウの番号を返す | なし |
| `nvim_open_win({buf}, {enter}, {config})` | ウィンドウを開く。`config` に `relative` を入れるとフローティングウィンドウ、`split` を入れると分割 | 28 |
| `nvim_win_close({win}, {force})` | ウィンドウを閉じる | 28 |
| `nvim_win_is_valid({win})` | ウィンドウがまだあるかを調べる | 28 |
| `nvim_win_get_cursor({win})` | カーソルの位置を `{ 行, 列 }` で返す | 16 |
| `nvim_win_set_cursor({win}, {pos})` | カーソルを動かす | 16 |
| `nvim_win_set_config({win}, {config})` | 開いたウィンドウの位置や大きさを変える | なし |

フローティングウィンドウの `config` でよく使うキーは、`relative`（`"editor"`、`"cursor"`、`"win"`）、`row`、`col`、`width`、`height`、`border`、`title`、`style = "minimal"` です。枠を付けないときは、0.13 の `winborder` オプションの値が使われます（第28章）。

## C.4 extmark とハイライト

| 関数 | 何をするか | 章 |
|---|---|---|
| `nvim_create_namespace({name})` | 名前空間を作る。同じ名前なら同じ番号を返す | 14 |
| `nvim_buf_set_extmark({buf}, {ns_id}, {line}, {col}, {opts})` | extmark を置く。`virt_text`、`virt_lines`、`hl_group`、`sign_text` などを `opts` に入れる | 29 |
| `nvim_buf_get_extmark_by_id({buf}, {ns_id}, {id}, {opts})` | extmark の今の位置を返す。編集で動いたあとの位置がわかる | 29 |
| `nvim_buf_get_extmarks({buf}, {ns_id}, {start}, {end}, {opts})` | 範囲の中の extmark の一覧を返す | なし |
| `nvim_buf_del_extmark({buf}, {ns_id}, {id})` | extmark を 1 つ消す | なし |
| `nvim_buf_clear_namespace({buf}, {ns_id}, {line_start}, {line_end})` | 名前空間の extmark をまとめて消す。`0, -1` で全部 | 14 |
| `nvim_set_hl({ns_id}, {name}, {val})` | ハイライトグループを決める。`ns_id` が `0` なら全体に効く。`default = true` で、使う人の設定を優先する | 29 |
| `vim.hl.range({buf}, {ns}, {hlgroup}, {start}, {finish}, {opts})` | 範囲に色を付ける | なし |
| `vim.hl.hl_op()` | ヤンクや貼り付けをした範囲を光らせる（`TextYankPost`、`TextPutPost` の中で呼ぶ） | 15 |

## C.5 autocmd

| 関数 | 何をするか | 章 |
|---|---|---|
| `nvim_create_augroup({name}, {opts})` | グループを作る。`{ clear = true }` で、読み込み直したときに前の登録を消す | 15 |
| `nvim_create_autocmd({event}, {opts})` | イベントに関数を登録する | 15 |
| `nvim_clear_autocmds({opts})` | 登録を消す。`{ group = g, buf = b }` でそのバッファの分だけ | 25 |
| `nvim_get_autocmds({opts})` | 登録の一覧を返す。テストで登録を確かめるときに使う | 17 |
| `nvim_exec_autocmds({event}, {opts})` | イベントを起こす。自分で作った `User` イベントを知らせるときに使う | なし |

`nvim_create_autocmd()` の `opts` でよく使うキーは、`group`、`pattern`（ファイル名や `FileType` の値）、`buf`（そのバッファだけ）、`callback`、`desc`、`once` です。0.13 で `buffer` は `buf` という名前になりました。古い名前も使えます（第44章）。

`callback` の関数は、引数のテーブル `ev` を受け取ります。中身は次のとおりです。

| キー | 中身 |
|---|---|
| `ev.buf` | イベントが起きたバッファ |
| `ev.win` | イベントが起きたウィンドウ |
| `ev.match` | 一致した名前（`FileType` ならファイルタイプ、ファイルのイベントならフルパス） |
| `ev.file` | ファイル名（フルパスにする前） |
| `ev.data` | イベントごとの追加の情報（`LspAttach` なら `client_id`） |
| `ev.event`、`ev.group`、`ev.id` | イベントの名前、グループ、登録の番号 |

`callback` が `true` を返すと、その登録は消えます。

## C.6 コマンドとキーマップ

| 関数 | 何をするか | 章 |
|---|---|---|
| `nvim_create_user_command({name}, {cmd}, {opts})` | ユーザーコマンドを作る | 15 |
| `nvim_buf_create_user_command({buf}, {name}, {cmd}, {opts})` | そのバッファだけのユーザーコマンドを作る（`ftplugin/` の中で使う） | 27 |
| `nvim_del_user_command({name})` | ユーザーコマンドを消す | なし |
| `vim.keymap.set({modes}, {lhs}, {rhs}, {opts})` | キーマップを作る。`rhs` に関数を渡せる | 14 |
| `vim.keymap.del({modes}, {lhs}, {opts})` | キーマップを消す | 14 |
| `nvim_get_keymap({mode})` | キーマップの一覧を返す | 17 |

`nvim_create_user_command()` の `opts` でよく使うキーは、`nargs`（`0`、`1`、`"?"`、`"*"`、`"+"`）、`range`、`bang`、`complete`、`desc` です。`cmd` に関数を渡すと、引数のテーブルを受け取ります。`args`（引数の文字列）、`fargs`（空白で分けた配列）、`bang`、`line1`、`line2`、`range`、`count`、`smods` が入っています。

`vim.keymap.set()` の `opts` でよく使うキーは、`desc`、`buf`（そのバッファだけ）、`silent`、`expr`、`remap` です。0.13 では `lhs` に配列を渡して、複数のキーを一度に割り当てられます（第44章）。

## C.7 オプションと変数

| 書き方 | 何をするか | 章 |
|---|---|---|
| `vim.o.{名前}` | オプションを読み書きする（`:set` と同じ） | 12 |
| `vim.bo[{buf}].{名前}` | バッファのオプション（`:setlocal` と同じ）。`[buf]` を省くと今のバッファ | 14 |
| `vim.wo[{win}].{名前}` | ウィンドウのオプション | 14 |
| `vim.opt_local.{名前}` | `:setlocal` と同じ。`:append()`、`:remove()` で一部だけ変えられる | 12 |
| `vim.g.{名前}` | グローバル変数（`g:`） | 12 |
| `vim.b[{buf}].{名前}` | バッファ変数（`b:`） | 32 |
| `vim.v.{名前}` | Vim の決まった変数（`v:`）。`vim.v.servername` など | 16 |
| `vim.env.{名前}` | 環境変数 | 23 |

## C.8 メッセージと入力

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.notify({msg}, {level}, {opts})` | メッセージを出す。`level` は `vim.log.levels.INFO`、`WARN`、`ERROR` など | 15 |
| `nvim_echo({chunks}, {history}, {opts})` | 色を付けたメッセージを出す。`chunks` は `{ { "文字", "ハイライト" } }` | 18 |
| `vim.ui.select({items}, {opts}, {on_choice})` | 一覧から選ばせる。結果はコールバックで受け取る | 22 |
| `vim.ui.input({opts}, {on_confirm})` | 文字を入力させる | 28 |
| `vim.print(...)` | 値を、テーブルの中身まで表示する | 12 |
| `vim.inspect({object}, {options})` | 値を、表示できる文字列にする | 13 |

## C.9 パスとファイル

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.fs.joinpath({...})` | パスをつなぐ | 24 |
| `vim.fs.normalize({path}, {opts})` | 区切りを `/` にそろえ、`~` や環境変数を展開する | 27 |
| `vim.fs.abspath({path}, {opts})` | フルパスにする | 34 |
| `vim.fs.relpath({base}, {target}, {opts})` | `base` から見た相対パスを返す。`base` の外なら `nil` | 28 |
| `vim.fs.basename({file})`、`vim.fs.dirname({file})` | ファイル名だけ / フォルダーだけを返す | 27 |
| `vim.fs.ext({file}, {opts})` | 拡張子を返す | 27 |
| `vim.fs.root({source}, {marker})` | 親のフォルダーをたどって、目印のファイルがあるフォルダーを返す | 27 |
| `vim.fs.find({names}, {opts})` | ファイルを探す | 27 |
| `vim.fs.dir({path}, {opts})` | フォルダーの中身を順に返す | 27 |
| `vim.uv.fs_stat({path})` | ファイルの情報を返す。無ければ `nil`。あるかどうかを調べるときに使う | 18 |
| `vim.fn.stdpath({what})` | `"config"`、`"data"`、`"cache"`、`"state"`、`"run"` などの場所を返す | 12 |
| `vim.fn.readfile({fname})`、`vim.fn.writefile({object}, {fname})` | ファイルを行の配列で読む / 書く | 33 |
| `vim.json.decode({str}, {opts})`、`vim.json.encode({obj}, {opts})` | JSON を読む / 書く | 33 |

## C.10 非同期の処理

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.system({cmd}, {opts}, {on_exit})` | 外部コマンドを動かす。`on_exit` を渡すと待たずに戻る。`:wait()` で終わるまで待つ | 15 |
| `vim.schedule({fn})` | 関数を、画面を触ってよいときに実行する。`vim.system()` のコールバックの中で使う | 28 |
| `vim.defer_fn({fn}, {timeout})` | 関数を、ミリ秒の後で実行する | 30 |
| `vim.uv.new_timer()` | タイマーを作る。くり返し実行するときに使う | 30 |
| `vim.uv.hrtime()` | ナノ秒の時刻を返す。かかった時間を測る | 40 |

`vim.system()` の `opts` でよく使うキーは、`cwd`、`env`、`stdin`、`text = true`（出力を文字列で受け取る）、`timeout` です。`on_exit` が受け取るテーブルには、`code`（終了コード）、`stdout`、`stderr` が入っています。

## C.11 quickfix と診断

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.fn.setqflist({list}, {action}, {what})` | quickfix リストを作る・足す。`{ title = …, items = … }` を `what` で渡す | 25 |
| `vim.fn.getqflist({what})` | quickfix リストを読む | 33 |
| `vim.diagnostic.set({namespace}, {buf}, {diagnostics}, {opts})` | 診断を出す。前に出した同じ名前空間の分は置き換わる | 20 |
| `vim.diagnostic.get({buf}, {opts})` | 診断の一覧を返す | 35 |
| `vim.diagnostic.reset({namespace}, {buf})` | 診断を消す | 35 |
| `vim.diagnostic.config({opts}, {namespace})` | 表示のしかたを決める（`virtual_text`、`signs`、`severity_sort` など） | 20 |
| `vim.diagnostic.setloclist({opts})` | 診断を location list に入れる | 20 |
| `vim.diagnostic.fromqflist({list}, {opts})` | quickfix の項目を診断に変える | 35 |

診断の 1 件は、`lnum`（0 から）、`col`（0 から）、`end_lnum`、`end_col`、`severity`（`vim.diagnostic.severity.ERROR` など）、`message`、`source`、`code` を持つテーブルです。

## C.12 LSP

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.lsp.config({name}, {cfg})` | 言語サーバーの設定を足す。`lsp/{name}.lua` に書いてもよい | 21 |
| `vim.lsp.enable({name}, {enable})` | 言語サーバーを有効にする | 20 |
| `vim.lsp.get_clients({filter})` | つながっているクライアントの一覧を返す。`{ bufnr = b, name = "clangd" }` で絞る | 20 |
| `vim.lsp.get_client_by_id({client_id})` | 番号からクライアントを返す（`LspAttach` の `ev.data.client_id` で使う） | 20 |
| `client:request({method}, {params}, {handler}, {bufnr})` | そのサーバーにリクエストを送る | 36 |
| `client:supports_method({method}, {bufnr})` | そのサーバーが機能に対応しているかを調べる | 20 |
| `vim.lsp.buf_request_all({bufnr}, {method}, {params}, {handler})` | つながっているすべてのサーバーにリクエストを送る | なし |
| `vim.lsp.util.make_position_params({win}, {position_encoding})` | カーソルの位置を、リクエストの引数の形にする | 36 |
| `vim.lsp.util.make_range_params({win}, {position_encoding})` | 選んだ範囲を、リクエストの引数の形にする | 36 |
| `vim.lsp.util.make_text_document_params({bufnr})` | バッファを、リクエストの引数の形にする | 36 |
| `vim.lsp.util.show_document({location}, {position_encoding}, {opts})` | サーバーが返した場所を開く | 36 |
| `vim.lsp.buf.format({opts})` | 整形する | 25 |
| `vim.lsp.inlay_hint.enable({enable}, {filter})` | インレイヒントの表示を切り替える | 20 |
| `vim.lsp.completion.enable({enable}, {client_id}, {bufnr}, {opts})` | 組み込みの補完を有効にする | 21 |

`make_position_params()` と `make_range_params()` の `position_encoding` には、`client.offset_encoding` を渡します。日本語のある行で桁がずれないようにするためです（第36章）。

## C.13 Tree-sitter

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.treesitter.start({buf}, {lang})` | そのバッファで Tree-sitter の色分けを始める | 19 |
| `vim.treesitter.language.add({lang}, {opts})` | パーサーを読み込む。見つからなければ `nil` を返す | 31 |
| `vim.treesitter.get_parser({buf}, {lang}, {opts})` | バッファのパーサーを返す。`:parse()` で構文木を作る | 29 |
| `vim.treesitter.get_string_parser({str}, {lang}, {opts})` | 文字列のパーサーを返す。テストで使う | 38 |
| `vim.treesitter.query.get({lang}, {query_name})` | `queries/{lang}/{query_name}.scm` を読み込む | 37 |
| `vim.treesitter.query.parse({lang}, {query})` | 文字列からクエリを作る | 29 |
| `Query:iter_matches({node}, {source}, {start}, {stop}, {opts})` | パターンに一致したまとまりを順に返す | 37 |
| `Query:iter_captures({node}, {source}, {start_row}, {end_row}, {opts})` | キャプチャを 1 つずつ順に返す | 29 |
| `vim.treesitter.get_node_text({node}, {source}, {opts})` | ノードの文字列を返す | 37 |
| `vim.treesitter.is_in_node_range({node}, {line}, {col})` | 位置がノードの中にあるかを調べる | 37 |
| `vim.treesitter.foldexpr({lnum})` | 構文木をもとにした折りたたみ（`foldexpr` に入れる） | 19 |

## C.14 ヘルスチェック、非推奨、版

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.health.start({name})` | `:checkhealth` の見出しを出す | 31 |
| `vim.health.ok({msg})`、`vim.health.info({msg})` | うまくいっていること / 知らせることを出す | 31 |
| `vim.health.warn({msg}, {...})`、`vim.health.error({msg}, {...})` | 警告 / エラーを出す。2 つ目からの引数は直し方の助言 | 31 |
| `vim.deprecate({name}, {alternative}, {version}, {plugin}, {backtrace})` | 古くなった関数を使った人に知らせる | 41 |
| `vim.version()` | 動いている Neovim の版を返す | 43 |
| `vim.version.range({spec})` | 版の範囲を作る。`:has(vim.version())` で調べる | 41 |
| `vim.fn.has({feature})` | 機能があるかを調べる。`has("nvim-0.13")`、`has("win32")` | 31 |
| `vim.fn.executable({expr})` | 外部コマンドがあるかを調べる | 15 |

## C.15 RPC

| 関数 | 何をするか | 章 |
|---|---|---|
| `vim.fn.sockconnect({mode}, {address}, {opts})` | ほかの Neovim につなぐ。チャンネルの番号を返す | 43 |
| `vim.rpcrequest({channel}, {method}, {...})` | API を呼んで、結果を待つ。2 つ目に `{ timeout = ミリ秒 }` を入れられる | 43 |
| `vim.rpcnotify({channel}, {method}, {...})` | API を呼び、結果を待たない | 43 |
| `vim.v.servername` | この Neovim の待ち受けの住所。C++ のクライアントに渡す | 43 |

## C.16 よく使う Vimscript の関数

`vim.fn.` を付けて呼びます。

| 関数 | 何をするか | 章 |
|---|---|---|
| `expand({string})` | `"%:p"`（今のファイルのフルパス）、`"<cword>"`（カーソルの下の単語）などを展開する | 15 |
| `fnamemodify({fname}, {mods})` | ファイル名を `:t`、`:r`、`:h` などで加工する | 27 |
| `fnameescape({string})` | Ex コマンドに渡すファイル名の特別な文字を逃がす | 38 |
| `getcwd()` | 今のフォルダーを返す | 24 |
| `line({expr})`、`col({expr})` | `"."`（カーソル）、`"v"`（選択の反対の端）、`"$"`（最後の行）の行や列を返す | 16 |
| `input({prompt})` | 入力を待つ（画面が止まる。`vim.ui.input()` のほうが行儀がよい） | 24 |
| `tempname()` | 一時ファイルの名前を返す | 34 |
| `mkdir({name}, {flags})` | フォルダーを作る。`"p"` で途中のフォルダーも作る | 38 |
| `filereadable({file})` | ファイルが読めるかを調べる | 15 |
| `strdisplaywidth({string})` | 画面に表示する幅を返す | 16 |
| `jobstart({cmd}, {opts})` | 外部のプロセスを動かし、RPC でつなぐこともできる | 43 |

## 参照した情報源

- `:help api`
- `:help api-indexing`
- `:help lua-guide`
- `:help lua-vim`
- `:help vim.fs`
- `:help vim.system()`
- `:help lsp-client`
- `:help treesitter`
- `:help health-dev`
- `:help vimscript-functions`（Vimscript の関数の一覧）
