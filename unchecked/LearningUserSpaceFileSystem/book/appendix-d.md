# 付録D　さらに速いI/O

第51章の`NativeFileDevice`は、1つのスレッドが1つの要求を出し、終わるのを待ちます。ここでは、その先にある仕組みを紹介します。どれも、本書では作っても測ってもいません。使う前に、自分の環境で測ってください。

## 何が遅さになるのか

第51章の方式で、時間のかかるところを並べます。

1. 要求ごとに、カーネルへ行って帰ってくる
2. 要求の数だけ、待っているスレッドが要る
3. ページキャッシュから、プログラムのメモリへ写す
4. CPUで展開し、GPUのメモリへ写す

速いSSDでは、多くの要求を同時に出しておかないと、本来の速さが出ません。HDDやSATA接続のSSDでは、ここまでの工夫より、並び順や、要求をまとめること（第36章）のほうが効きます。

## 要求をまとめて渡す

いくつもの要求を配列に書いておき、1回でカーネルに渡します。完了も、配列に届いたものをまとめて受け取ります。1と2の費用が減ります。

| OS | 仕組み |
|---|---|
| Linux | `io_uring` |
| Windows | `IoRing`。完了だけをまとめて受け取るなら、I/O completion ports（IOCP） |
| macOS | 同じ形の仕組みはない。`pread`をいくつかのスレッドで呼ぶか、Dispatch I/Oを使う |

```mermaid
flowchart LR
    game["Streamer"] -->|"要求を並べる"| sq["渡す待ち行列"] --> kernel["カーネル"]
    kernel -->|"終わったものを並べる"| cq["受け取る待ち行列"] --> game
```

本書の`BlockDevice`は「終わるまで待つ」約束なので、そのままでは合いません。`Streamer`の中で、`take_batch`が選んだ要求を渡し、完了を受け取るスレッドを1つ置く形に変えます。`BlockDevice`に、待たない読み込みを加えることになります。`FileSystem`や`Vfs`、ゲーム側のコードは変わりません。

## ページキャッシュを通さない

OSのページキャッシュを使わず、ドライブから直接、プログラムのメモリへ読む方法です。Linuxでは`O_DIRECT`、Windowsでは`FILE_FLAG_NO_BUFFERING`、macOSでは`F_NOCACHE`を使います。

- 位置、長さ、メモリの先頭を、決められた大きさ（多くは4,096バイト）の倍数にそろえる必要がある
- 同じデータを2回読めば、2回ともドライブから読む。自分のキャッシュ（第32章）が欠かせない
- OSが先読みをしてくれない。先読み（第36章）も自分で行う

アーカイブは、`asset_align`を4,096にして作れます。`BufferPool`のメモリは、この境界にはそろっていないので、確保の仕方を変える必要があります。

## GPUに直接届ける

画像や形のデータは、最後にはGPUのメモリに置かれます。CPUを通る回り道を減らす仕組みがあります。

| 環境 | 仕組み |
|---|---|
| Windows | DirectStorage |
| Apple製品 | Metalの、ファイルから読む機能（Fast Resource Loading） |

DirectStorageでは、GPUで展開する圧縮形式も使えます。展開を計算の得意なGPUに任せれば、第37章の展開スレッドの仕事が減ります。

本書の設計で変わるのは、次の点です。

- チャンクの圧縮方法を選べるようにする。`ChunkRecord`には方法を書く場所がないので、形式の版を上げる
- 読む先として、CPUのメモリのほかに、GPUの資源を指定できるようにする
- 小さなファイルや、CPUで使うデータは、今までの道を通す

## どこから始めるか

1. コールド状態で、`Streamer`の`threads`を増やして測る。速くなるなら、同時に出す要求の数が足りていない
2. 展開に時間がかかっているなら、`decode_threads`を増やす
3. それでも足りず、対象の環境が決まっているなら、OSの仕組みを1つだけ試す
4. 1日で試せる小さな測定プログラムを、組み込む前に書く

道具が新しいほど、使える環境は限られ、直しにくい問題に出会います。多くのゲームは、2の段階で十分に速くなります。

## 参考資料

- [Jens Axboe：Efficient IO with io_uring](https://kernel.dk/io_uring.pdf)
- [Microsoft Learn：I/O completion ports](https://learn.microsoft.com/en-us/windows/win32/fileio/i-o-completion-ports)
- [Microsoft Learn：ioringapi.h header](https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/)
- [Microsoft Learn：File Buffering](https://learn.microsoft.com/en-us/windows/win32/fileio/file-buffering)
- [Microsoft：DirectStorage](https://github.com/microsoft/DirectStorage)
- [Apple Developer Documentation：Resource Loading](https://developer.apple.com/documentation/metal/resource-loading)
