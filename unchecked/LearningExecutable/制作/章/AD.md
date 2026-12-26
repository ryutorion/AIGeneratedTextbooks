# 付録D 用語集

章の列は、その言葉を最初に説明した章です。

| 用語 | 英語 | 意味 | 章 |
|---|---|---|---|
| 実行可能ファイル | executable file | OSがメモリに載せて動かせるように、機械語と配置の情報をまとめたファイル | 1 |
| 16進ダンプ | hex dump | ファイルの中身を、位置、16進の値、文字の3列で表したもの | 3 |
| オフセット | offset | ある基準からの距離（バイト数） | 3 |
| ファイルオフセット | file offset | ファイルの先頭からの距離 | 3 |
| エンディアン | endianness | 複数のバイトからなる数を、どちらの端から並べるか | 4 |
| リトルエンディアン | little endian | 下位のバイトを先に置く並べ方 | 4 |
| ビッグエンディアン | big endian | 上位のバイトを先に置く並べ方 | 4 |
| マジックナンバー | magic number | 形式を見分けるために、決まった場所に置かれる値 | 7 |
| 診断 | diagnostic | 読み取り中に見つけた問題の記録。位置と理由を持つ | 5 |
| クロスビルド | cross build | 動かす環境とは別の環境で作ること | 2 |
| アラインメント | alignment | 位置やサイズを、決まった数の倍数にそろえること | 12 |
| PE | Portable Executable | Windowsの実行可能ファイルの形式 | 1 |
| ELF | Executable and Linkable Format | Linuxなどの実行可能ファイルの形式 | 1 |
| Mach-O | Mach object | macOSやiOSの実行可能ファイルの形式 | 1 |
| COFFファイルヘッダー | COFF file header | PEの、CPUやセクションの数を記すヘッダー | 9 |
| オプショナルヘッダー | optional header | PEの、読み込みに必要な情報を記すヘッダー。実行ファイルでは必須 | 10 |
| データディレクトリ | data directory | PEの各種の表の場所を記した、番号順の目録 | 11 |
| ImageBase | image base | PEを置く予定の仮想アドレス | 10 |
| VA | virtual address | メモリ上の絶対的な位置 | 10 |
| RVA | relative virtual address | PEで、ImageBaseから数えたメモリ上の位置 | 10 |
| セクション | section | 種類の同じデータのまとまり | 12 |
| セグメント | segment | メモリに載せる単位。ELFとMach-Oで使う | 28 |
| プログラムヘッダー | program header | ELFで、セグメントを記す表の1件 | 28 |
| セクションヘッダー | section header | ELFで、セクションを記す表の1件 | 29 |
| ロードコマンド | load command | Mach-Oで、読み込みの指示や情報の場所を表す1件 | 37 |
| インポート | import | 別のファイルにある関数や変数を使うこと | 14 |
| エクスポート | export | 自分の関数や変数を、ほかのファイルへ公開すること | 15 |
| インポート名表 | import name table、INT | 必要な関数の名前の並び。読み込み後も変わらない | 14 |
| インポートアドレス表 | import address table、IAT | 関数のアドレスを書き込む枠の並び | 14 |
| 序数 | ordinal | PEで、関数を番号で指定するための値 | 14 |
| 転送エクスポート | forwarder | 別のDLLの関数を指す、PEのエクスポート | 15 |
| 再配置 | relocation | 置き場所が決まったあとに、値を直すこと。またはその指示 | 34 |
| ベース再配置 | base relocation | PEで、ImageBaseと違う場所に置いたときの再配置 | 16 |
| ASLR | address space layout randomization | 置き場所を毎回変えて、攻撃を難しくする仕組み | 16 |
| リソース | resource | アイコンや版の情報など、プログラムに添えたデータ | 17 |
| TLS | thread-local storage | スレッドごとに別の値を持つ変数の仕組み | 18 |
| アンワインド | unwind | 呼び出し元へ戻れるように、スタックとレジスターを元に戻すこと | 19 |
| 再現可能ビルド | reproducible build | 同じ入力から、いつでも同じバイト列を作ること | 9 |
| 制御フローガード | Control Flow Guard、CFG | 間接的な呼び出しの行き先を、許可された場所に限る仕組み | 22 |
| Authenticode | Authenticode | PEなどに付ける、Microsoftの署名の方式 | 23 |
| メタデータ | metadata | .NETで、型やメソッドなどの情報を記した表の集まり | 24 |
| トークン | token | .NETで、メタデータの表と行を指す4バイトの値 | 24 |
| Arm64EC | Arm64 Emulation Compatible | x64のコードと同じプロセスで動かせる、Arm64の規約 | 26 |
| シンボル表 | symbol table | 関数や変数の名前と値の表 | 30 |
| 動的セクション | dynamic section | ELFで、動的ローダーに必要な情報を集めた表 | 31 |
| 動的ローダー | dynamic loader | 必要なライブラリを読み込み、アドレスをつなぐプログラム | 31 |
| PLT | procedure linkage table | GOTの枠を読んで飛ぶ、短いコードの並び | 35 |
| GOT | global offset table | アドレスを書き込む枠の並び | 35 |
| 遅延束縛 | lazy binding | 最初に呼ばれたときに、関数のアドレスを探すこと | 35 |
| PIE | position-independent executable | どのアドレスに置いても動く実行ファイル | 36 |
| Universal Binary | fat binary | 複数のCPU向けのMach-Oを束ねたファイル | 39 |
| 2段階の名前空間 | two-level namespace | Mach-Oで、名前とライブラリの組でシンボルを区別する方式 | 40 |
| dyld | dynamic linker | Appleの環境の動的ローダー | 37 |
| dyld shared cache | dyld shared cache | システムのライブラリをまとめた、macOSのファイル | 40 |
| LEB128 | little endian base 128 | 値の大きさで長さが変わる整数の表し方 | 41 |
| リベース | rebase | Mach-Oで、自分の中を指すポインターを直すこと | 42 |
| バインド | bind | Mach-Oで、ほかのライブラリのアドレスを書くこと | 42 |
| chained fixups | chained fixups | 書き換える場所自体に指示を埋め込む、Mach-Oの新しい方式 | 43 |
| トライ | trie | 共通の先頭部分を共有して、文字列の集まりを表す木 | 44 |
| アドホック署名 | ad-hoc signature | 証明書を使わず、ハッシュだけを記した署名 | 45 |
| ファジング | fuzzing | 壊した入力を大量に与えて、間違いを探す方法 | 49 |
| 差分テスト | differential testing | 別の実装と結果を比べて、間違いを探す方法 | 50 |
