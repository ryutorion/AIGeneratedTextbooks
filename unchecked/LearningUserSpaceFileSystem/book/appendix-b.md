# 付録B　OSにマウントする仕組み

本書のファイルシステムは、ゲームのプロセスの中だけで働きます。エクスプローラーや`ls`からは見えません。

一方で、「ユーザースペースファイルシステム」という言葉は、**OSから見えるフォルダーやドライブを、ふつうのプログラムで実装する仕組み**を指すことも多くあります。ここでは、そちらの仕組みと、本書の`FileSystem`をつなぐ考え方を紹介します。コードは作っていません。

## 仕組み

ほかのプログラムがファイルを開くと、要求はまずカーネルに届きます。カーネルの中の小さな部品が、それを、あなたのプログラムへ回します。

```mermaid
sequenceDiagram
    participant A as メモ帳など
    participant K as カーネル
    participant F as あなたのプログラム
    A->>K: 開いて読みたい
    K->>F: この位置を読んでほしい
    F-->>K: バイト列
    K-->>A: バイト列
```

1回の要求で、プロセスの間を何度も行き来します。本書の方式より遅くなりますが、どんなプログラムからも使えます。

## 主な仕組み

| OS | 名前 | 特徴 |
|---|---|---|
| Linux | FUSE（`libfuse`） | カーネルに標準で入っている。最も広く使われている |
| macOS | FSKit | Appleが提供する、カーネルの外でファイルシステムを作るための仕組み |
| Windows | WinFsp | FUSEに似たAPIも持つ。ドライバーのインストールが要る |
| Windows | Dokany | 同じく、ドライバーのインストールが要る |

## 本書のFileSystemをつなぐなら

求められる関数は、本書の`FileSystem`とよく似ています。

| OS側の要求 | 本書の関数 | 違い |
|---|---|---|
| 属性を調べる | `stat` | 日時、所有者、権限も求められる。固定の値を返す |
| 開く、閉じる | `open`、`close` | 開き方の指定が細かい。書き込みは断る |
| 読む | `read` | ほぼ同じ |
| 一覧 | `list` | `.`と`..`も求められることがある |
| 名前から番号を引く | なし | 本書の`Node`は、開いているあいだだけの番号。ずっと変わらない番号が要る |

読み取り専用のアーカイブなら、最初の4つだけで、かなりのことができます。

気をつけることは、次のとおりです。

- 要求は、いくつものスレッドから同時に届く。`FileSystem`の「[任意]」の約束が、そのまま役に立つ
- パスは、正規化されていない形で届く。`VPath::parse`を通す
- プログラムが止まると、そのフォルダーに触った全部のプログラムが待たされる
- 書き込みを受け付けるなら、部分的な書き換え、追記、切り詰めなど、本書が省いた操作が全部要る

## いつ役に立つか

- 開発中に、アーカイブの中身を、ふだん使っているツールで見る
- 大きなアーカイブの一部だけを、画像ビューアーで開く

**遊ぶ人に配るゲームには、勧めません。** ドライバーのインストールや、特別な権限が必要になることがあるからです。中身を見るだけなら、`hako-inspect`にファイルを取り出す機能を加えるほうが簡単です（第24章の演習）。

## 参考資料

- [libfuse](https://github.com/libfuse/libfuse)
- [WinFsp](https://github.com/winfsp/winfsp)
- [Dokany](https://github.com/dokan-dev/dokany)
- [Apple Developer Documentation：FSKit](https://developer.apple.com/documentation/fskit)
- [Linux Kernel Documentation：Overview of the Linux Virtual File System](https://www.kernel.org/doc/html/latest/filesystems/vfs.html)
