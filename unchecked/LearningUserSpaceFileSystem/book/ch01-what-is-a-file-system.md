# 第1章　ファイルシステムとは何か

## この章で作るもの

2個のファイルを1個の大きなファイルに詰め、名前を指定して取り出すプログラムを書きます。80行ほどの小さなものですが、本書で育てていくライブラリの原型です。

章の終わりには、次の3つを自分の言葉で説明できるようになります。

- ファイルシステムが何を管理しているのか
- 本書の「ユーザースペースファイルシステム」と、OSにマウントする仕組みの違い
- 完成したライブラリが、どの部品からできているのか

## 問題：ディスクは名前を知らない

普段、私たちは`stage/01.map`のような名前でファイルを開きます。しかしSSDが受け付けるのは、おおまかに言えば「何番目の区画から、これだけ読め」という要求だけです。SSDには、名前もディレクトリもファイルサイズもありません。

では、名前から場所へは誰が変換しているのでしょうか。それが**ファイルシステム（file system）**です。ファイルシステムは、次の4つを管理します。

| 管理するもの | 答えられる質問 |
|---|---|
| 名前 | `stage/01.map`はどのファイルか |
| 場所 | そのファイルの中身は、保存先のどこにあるか |
| 空き領域 | 新しいデータを、どこに書いてよいか |
| 整合性 | 書き込みの途中で電源が落ちても、上の3つは正しいか |

仕組みを知るいちばんの近道は、小さなものを作ることです。

## 考え方：1個のファイルを「保存先」に見立てる

本物のSSDを直接操作する代わりに、1個のファイルを保存先に見立てます。このように、内部にファイルシステムを持つファイルを**イメージ（image）**と呼びます。

2個のファイルを、前から順に詰めてみます。

```mermaid
flowchart LR
    subgraph toc["目次"]
        A["title.txt<br/>位置 0、サイズ 10"]
        B["stage/01.map<br/>位置 10、サイズ 13"]
    end
    subgraph img["toy.img"]
        C["0〜9<br/>HAKO QUEST"] --- D["10〜22<br/>####..@..####"]
    end
    A --> C
    B --> D
```

イメージの中には、中身がすき間なく並ぶだけです。どこからどこまでが何なのかは、別に持っている表がなければ分かりません。この表が、4つの管理対象のうちの「名前」と「場所」に当たります。

## 実装：詰めて、取り出す

表の1行を表す型です。

`code/ch01/toy_image.cpp`（抜粋）：

```cpp
struct Item {
    std::string name;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};
```

詰める側は、中身を書きながら位置を控えます。

`code/ch01/toy_image.cpp`（抜粋）：

```cpp
// 中身を順に書き、位置とサイズを控える
std::vector<Item> pack(const std::string& image) {
    const std::pair<std::string, std::string> sources[] = {
        {"title.txt", "HAKO QUEST"},
        {"stage/01.map", "####..@..####"},
    };
    std::ofstream out(image, std::ios::binary);
    std::vector<Item> items;
    std::uint64_t offset = 0;
    for (const auto& [name, body] : sources) {
        out.write(body.data(), static_cast<std::streamsize>(body.size()));
        items.push_back({name, offset, body.size()});
        offset += body.size();
    }
    return items;
}
```

取り出す側は、表から位置を調べ、イメージのその部分だけを読みます。

`code/ch01/toy_image.cpp`（抜粋）：

```cpp
// 名前から位置を調べ、イメージのその部分だけを読む
std::string read(const std::string& image, const std::vector<Item>& items, std::string_view name) {
    for (const Item& item : items) {
        if (item.name == name) {
            std::ifstream in(image, std::ios::binary);
            in.seekg(static_cast<std::streamoff>(item.offset));
            std::string body(static_cast<std::size_t>(item.size), '\0');
            in.read(body.data(), static_cast<std::streamsize>(body.size()));
            return body;
        }
    }
    return "(not found)";
}
```

残りは、結果を表示する`main`と、イメージを16進数で表示する`dump`です。プログラム全体は[code/ch01/toy_image.cpp](../code/ch01/toy_image.cpp)にあります。

### 動かす

プロジェクトの作り方は次章で扱うので、ここではコンパイラを直接呼びます。スタートメニューから「x64 Native Tools Command Prompt for VS」を開き、`code/ch01`に移動して実行します。

```text
cl /std:c++23 /EHsc /utf-8 /W4 /permissive- toy_image.cpp
toy_image.exe
```

Linuxでは次のとおりです。

```text
g++ -std=c++23 -Wall -Wextra -Wpedantic toy_image.cpp -o toy_image
./toy_image
```

次のように表示されます。

```text
title.txt      offset=0   size=10
stage/01.map   offset=10  size=13
00000000  48 41 4b 4f 20 51 55 45 53 54 23 23 23 23 2e 2e  HAKO QUEST####..
00000010  40 2e 2e 23 23 23 23                             @..####
stage/01.map -> ####..@..####
stage/02.map -> (not found)
```

`0x0a`（10）から始まる`23 23 23 23`が、`stage/01.map`の先頭の`####`です。表にある`offset=10`と一致しています。

## 確かめる：このプログラムに足りないもの

名前から場所を引けたので、「名前」と「場所」の管理は、いちおうできています。けれども、実用にはほど遠いものです。何が足りないのか、試してみましょう。

`main`から`pack`の呼び出しを消し、前回作った`toy.img`を読もうとすると、どうなるでしょうか。中身は残っているのに、読めません。表がメモリの中にしかなく、プログラムの終了とともに消えたからです。

ほかにも問題があります。

| 足りないもの | 起きる問題 | 解決する章 |
|---|---|---|
| 目次がイメージに入っていない | 作ったプログラムでしか読めない | 第16章 |
| 検索が先頭からの総当たり | ファイルが1万個あると遅い | 第18章 |
| `(not found)`という文字列でエラーを返す | 本当にその中身のファイルと区別できない | 第4章 |
| 失敗を調べていない | ディスクが満杯でも成功したように見える | 第4章 |
| 後から書き足せない | セーブデータに使えない | 第40〜44章 |
| 途中で落ちたら終わり | セーブデータが壊れる | 第45〜47章 |

本書は、この表を上から順に片づけていく本です。

## 本書が作るもの、作らないもの

### カーネルの中と外

WindowsのNTFSやLinuxのext4は、OSの**カーネル（kernel）**の中で動きます。カーネルはハードウェアを直接扱う特別な部分で、ゲームのような普通のプログラムは、その外側の**ユーザースペース（user space）**で動きます。

「ユーザースペースファイルシステム」という言葉は、2つの違うものを指します。

```mermaid
flowchart TB
    subgraph mount["OSにマウントする方式（FUSE、WinFsp、ProjFS）"]
        direction TB
        G1[ゲーム] -->|普通のファイルとして開く| K1[カーネル]
        K1 -->|問い合わせを転送| P1[別のプロセスのファイルシステム]
        P1 -->|実際の読み書き| K1
    end
    subgraph lib["ライブラリ方式（本書）"]
        direction TB
        G2["ゲーム + hako<br/>（同じプロセス）"] -->|1個の大きなファイルを読む| K2[カーネル]
    end
```

| | OSにマウントする方式 | ライブラリ方式（本書） |
|---|---|---|
| 見え方 | ドライブやディレクトリ。どのプログラムからも使える | OSからは1個のファイル。中身はゲームだけが分かる |
| 呼び出しの経路 | カーネルを経由して別のプロセスへ往復する | 関数呼び出し |
| 導入 | ドライバーや機能の有効化が必要なことがある | 実行ファイルに含まれる |
| 向いている用途 | 既存のプログラムに、そのまま使わせたい | 自分のプログラムで速さと配布のしやすさがほしい |

本書が作るのは右側です。プレイヤーの環境にドライバーを入れてもらう必要がなく、読み込みのたびに別のプロセスへ往復することもありません。その代わり、画像編集ソフトでイメージの中の画像を直接開くことはできません。開発中に不便なので、第8章では、普通のファイルをそのまま読む部品も作ります。

左側の方式が必要になったときのために、付録Bで接続方法の概要を紹介します。

### 完成図

名前空間は`hako`です。完成したときの構成を示します。

```mermaid
flowchart TB
    Game[ゲームコード] --> Stream["非同期ストリーミング<br/>優先度、キャンセル、キャッシュ、並列展開"]
    Stream --> VFS["VFS<br/>仮想パス、マウント、オーバーレイ、ハンドル"]
    VFS --> Mem["MemoryFs<br/>テストと一時データ"]
    VFS --> Host["HostDirFs<br/>開発中のばらファイル"]
    VFS --> Arc["ArchiveFs<br/>読み取り専用の出荷アセット"]
    VFS --> Save["SaveFs<br/>壊れないセーブデータ"]
    Arc --> Dev["BlockDevice<br/>位置を指定した読み書き"]
    Save --> Dev
    Dev --> D1[MemoryDevice]
    Dev --> D2[StdFileDevice]
    Dev --> D3[FaultInjectionDevice]
    Dev --> D4[NativeFileDevice]
```

下から見ると役割が分かれています。

- **BlockDevice**は「何バイト目から、これだけ読む・書く」だけを受け持ちます。本章の冒頭で述べたSSDの役です
- **ArchiveFs**と**SaveFs**は、その上で名前や場所を管理します。ゲームのアセットは出荷後に書き換えないので、読み取り専用と割り切って速くします。セーブデータは書き込みがあるので、壊れないことを優先します
- **VFS（virtual file system、仮想ファイルシステム）**は、どのファイルシステムにあるかを隠し、1つの入口にまとめます
- **非同期ストリーミング**は、ゲームのフレームを止めずに読み込む仕組みです

読み取り専用のものと書き込めるものを1つにまとめないのは、必要な工夫が正反対だからです。書き込まないと決めれば、空き領域の管理も途中で落ちたときの備えもいりません。

## 設計を振り返る

「ばらのファイルを`std::ifstream`で開けば済むのでは」という疑問は正当です。小さなゲームなら、それで足ります。ファイルシステムを自作すると、ツール、形式の互換性、不具合の調査という負担も背負います。

自作に見合う理由があるかどうかは、測ってから決めるべきです。第3章で実際に測ります。

本章の設計で、後の章まで残るものと変わるものを整理しておきます。

- **残る**：中身を連続して置き、目次から位置を引く構造
- **変わる**：目次の置き場所（第16章）、検索方法（第18章）、エラーの返し方（第4章）、開きっぱなしにするかどうか（第3章）

## 演習

1. **確認**：`toy.img`の中で、`stage/01.map`の最後の文字は何バイト目にありますか。16進ダンプで確かめてください。
2. **改造**：3個目のファイル`stage/02.map`を加えてください。ただし、中身は`stage/01.map`とまったく同じにします。イメージを大きくせずに済ませる方法はあるでしょうか。
3. **設計**：目次をイメージの中に入れるとしたら、先頭と末尾のどちらに置きますか。それぞれの利点を挙げてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linuxカーネル文書：FUSE](https://docs.kernel.org/filesystems/fuse/index.html)
- [WinFsp](https://winfsp.dev/)
- [Microsoft Learn：Windows Projected File System](https://learn.microsoft.com/en-us/windows/win32/projfs/projected-file-system)
