# 第23章　圧縮したデータを途中から読む

## この章で作るもの

圧縮と展開がそろいました。この章では、アーカイブに組み込みます。

ただ組み込むだけだと、困ったことが起きます。`read`は、ファイルの途中からでも読める約束になっているからです。圧縮したままで、この約束を守れるようにします。

## 問題：最後の1バイトのために、全部を展開する

LZ4は、すでに展開した内容を参照しながら進みます。100 MBの音声ファイルを1個のブロックとして圧縮すると、最後の1バイトを読むだけでも、先頭から100 MB全部を展開しなければなりません。

1 MiBの単位で圧縮したデータから、4 KiBだけを読む時間を測りました。圧縮していなければ5マイクロ秒で終わる読み込みに、438マイクロ秒かかりました（後の測定です）。約90倍です。

## 考え方：決まった大きさに区切る

ファイルを、決まった大きさの**チャンク（chunk）**に区切り、それぞれを独立に圧縮します。

```mermaid
flowchart LR
    subgraph plain["元のファイル（150 KiB）"]
        p0["0〜64 KiB"] --- p1["64〜128 KiB"] --- p2["128〜150 KiB"]
    end
    subgraph packed["アーカイブの中"]
        c0["チャンク0<br/>30 KiB"] --- c1["チャンク1<br/>25 KiB"] --- c2["チャンク2<br/>9 KiB"]
    end
    p0 --> c0
    p1 --> c1
    p2 --> c2
```

位置100,000から10バイトを読むなら、100,000 ÷ 65,536 = 1あまり34,464なので、チャンク1だけを読んで展開し、34,464バイト目から10バイトを取り出します。

元の大きさが一定なので、どのチャンクかは割り算だけで決まります。圧縮後の大きさはまちまちなので、アーカイブの中の位置は表に書いておきます。

### どの大きさにするか

小さくすると、余分に展開する量が減ります。その代わり、チャンクをまたいだ繰り返しを利用できず、縮み方が悪くなります。表も大きくなります。測って決めることにします。

### 縮まないチャンク

前章で、乱数は圧縮するとかえって大きくなりました。画像や音声の多くは、専用の形式で圧縮済みなので、これに近い状態です。

チャンクごとに試し、16分の1以上縮まなければ、そのまま書きます。そのままのチャンクは、展開しなくてよいだけでなく、必要な部分だけを直接読めます。

### 形式の変更

目次に、チャンクの表を加えます。1個は16バイトです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u64 | `offset` | アーカイブの先頭からの位置 |
| 8 | u32 | `stored_size` | 書かれている大きさ。展開後と同じなら無圧縮 |
| 12 | u32 | `crc` | 書かれているバイト列のCRC32C |

圧縮したかどうかの印は、別に持ちません。圧縮したものは必ず小さくなっているので、大きさを比べれば分かります。`crc`は、次章の検査ツールで使います。読み込みのたびに確かめることはしません。

ファイルの項目からは、データの位置がなくなり、最初のチャンクの番号に替わります。

| 位置 | 型 | 名前 |
|---:|---|---|
| 0 | u64 | `path_hash` |
| 8 | u64 | `size` |
| 16 | u32 | `first_chunk` |
| 20 | u32 | `name_offset` |
| 24 | u16 | `name_length` |
| 26 | u16 | `leaf_offset` |
| 28 | u32 | `reserved` |

チャンクの個数は、`size`を`chunk_size`で割って切り上げれば分かるので、書きません。

ヘッダーには`chunk_count`と`chunk_size`が加わり、80バイトになりました。予約領域は使い切っていたので、大きさを変えるしかありませんでした。

`archive-demo`の出力で確かめます。

```text
00000000  48 41 4b 4f 41 52 43 00 00 00 00 00 02 00 00 00  HAKOARC.........
00000010  70 00 00 00 00 00 00 00 c0 00 00 00 00 00 00 00  p...............
00000020  10 c6 65 99 47 99 f6 f5 7f c2 f5 2b 36 4b 08 f8  ..e.G......+6K..
00000030  10 00 00 00 08 00 00 00 02 00 00 00 02 00 00 00  ................
00000040  00 00 01 00 00 00 00 00 00 00 00 00 e0 3d 12 40  .............=.@
00000050  68 61 6b 6f 21 21 00 00 00 00 00 00 00 00 00 00  hako!!..........
00000060  68 65 6c 6c 6f 00 00 00 00 00 00 00 00 00 00 00  hello...........
00000070  ef b8 15 bd 31 36 21 0f 05 00 00 00 00 00 00 00  ....16!.........
00000080  01 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00  ................
00000090  13 ec 4d 45 74 1e 1e 47 06 00 00 00 00 00 00 00  ..MEt..G........
000000a0  00 00 00 00 05 00 00 00 07 00 02 00 00 00 00 00  ................
000000b0  00 00 00 00 01 00 00 00 01 00 00 00 01 00 00 00  ................
000000c0  0c 00 00 00 00 00 00 00 01 00 00 00 01 00 00 00  ................
000000d0  02 00 00 00 00 00 00 00 0c 00 00 00 01 00 00 00  ................
000000e0  50 00 00 00 00 00 00 00 06 00 00 00 dc 6f ae 94  P............o..
000000f0  60 00 00 00 00 00 00 00 05 00 00 00 4c bb 71 9a  `...........L.q.
00000100  61 2e 74 78 74 64 2f 62 2e 74 78 74 64 00 00 00  a.txtd/b.txtd...
00000110  00 00 00 00 00 00 00 00 00 00 00 00 02 00 00 00  ................
00000120  00 00 00 00 00 00 00 00 00 00 00 00 01 00 00 00  ................
d/b.txt: hako!!
```

目次は`0xc0`ではなく、ヘッダーの`0x10`に書かれた`0x70`から始まります。長さが`0xc0`です。チャンクの表は、ファイル2個とディレクトリ2個の後の`0xe0`からです。最初のチャンクは位置`0x50`、大きさ6なので、`hako!!`を指しています。どちらも短すぎて縮まないため、そのまま入っています。

## 実装

`code/ch23`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_format.hpp` | チャンクの表 |
| `include/hako/archive_writer.hpp`、`src/archive_writer.cpp` | チャンクごとの圧縮 |
| `include/hako/scratch.hpp` | 一時的なメモリ |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | チャンクごとの読み込み |
| `include/hako/file_system.hpp`と、その実装すべて | `read`の引数を追加 |
| `bench/chunk_size.*` | 測定 |

### 段階1：チャンクごとに書く

`code/ch23/src/archive_writer.cpp`（抜粋）：

```cpp
Status ArchiveWriter::append_chunk(ByteSpan plain) {
    std::vector<std::byte> packed;
    ByteSpan stored = plain;
    if (options_.compress) {
        packed = lz4_compress(plain);
        if (packed.size() + plain.size() / 16 < plain.size()) { // 少ししか縮まないなら使わない
            stored = packed;
        }
    }
    chunks_.push_back({.offset = position_,
                       .stored_size = static_cast<std::uint32_t>(stored.size()),
                       .crc = crc32c(stored)});
    return append(stored);
}
```

`add`は、データを`chunk_size`ずつに切り、この関数を呼びます。1個のファイルのチャンクは、続けて並びます。

重複排除で覚えるのも、データの位置ではなく、最初のチャンクの番号に変えました。

### 段階2：途中で使うメモリ

圧縮したチャンクを読むには、呼び出し側のメモリとは別に、圧縮データを置く場所が必要です。さらに、チャンクの一部だけが欲しいときは、展開した全体を置く場所も要ります。

読むたびに確保すると、時間がかかります。`ArchiveFs`が1個持つと、複数のスレッドから同時に読めなくなります。そこで、呼び出し側が持ち、使い回すことにします。

`code/ch23/include/hako/scratch.hpp`：

```cpp
#pragma once
// 読み込みの途中で使う、一時的なメモリ。呼び出し側が持ち、何度も使い回す。
#include "hako/bytes.hpp"

namespace hako {

// [単一] スレッドごとに1個用意する
class Scratch {
public:
    // sizeバイト以上の場所を貸す。前に貸した場所は無効になる。
    // 確保するのは、これまでの最大より大きいときだけ
    MutableByteSpan get(std::size_t size) {
        if (buffer_.size() < size) {
            buffer_.resize(size);
        }
        return std::span(buffer_).first(size);
    }

private:
    std::vector<std::byte> buffer_;
};

} // namespace hako
```

最初の数回で必要な大きさまで育ち、その後は確保が起きません。必要なのは、最大でチャンク2個分です。

`FileSystem::read`は、この`Scratch`を受け取るように変えます。

`code/ch23/include/hako/file_system.hpp`（抜粋）：

```cpp
    // offsetが末尾以降なら0。読み込み先も、途中で使うscratchも、呼び出し側が用意する
    virtual Result<std::size_t> read(Node node, std::uint64_t offset, MutableByteSpan dst,
                                     Scratch& scratch) = 0;
```

`MemoryFs`と`HostDirFs`は、受け取るだけで使いません。`Vfs`は自分で1個持っているので、ゲームのコードは変わりません。

### 段階3：チャンクごとに読む

`code/ch23/src/archive_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> ArchiveFs::read(Node node, std::uint64_t offset, MutableByteSpan dst,
                                    Scratch& scratch) {
    assert(node.index < entries_.size() && node.generation == 1);
    const EntryRecord& entry = entries_[node.index];
    if (offset >= entry.size) {
        return std::size_t{0};
    }
    const auto total =
        static_cast<std::size_t>(std::min<std::uint64_t>(dst.size(), entry.size - offset));
    for (std::size_t done = 0; done < total;) {
        const std::uint64_t at = offset + done;
        const std::uint64_t index = at / header_.chunk_size;
        const std::uint64_t begin = index * header_.chunk_size;
        const auto plain_size = static_cast<std::size_t>(
            std::min<std::uint64_t>(header_.chunk_size, entry.size - begin));
        const auto skip = static_cast<std::size_t>(at - begin); // このチャンクで、要らない先頭
        const std::size_t count = std::min(plain_size - skip, total - done);
        const ChunkRecord& chunk = chunks_[entry.first_chunk + static_cast<std::size_t>(index)];
        HAKO_TRY(read_chunk(chunk, plain_size, skip, dst.subspan(done, count), scratch));
        done += count;
    }
    return total;
}
```

`code/ch23/src/archive_fs.cpp`（抜粋）：

```cpp
Status ArchiveFs::read_chunk(const ChunkRecord& chunk, std::size_t plain_size, std::size_t skip,
                             MutableByteSpan dst, Scratch& scratch) const {
    if (chunk.stored_size == plain_size) { // 無圧縮。必要な部分だけを、直接読む
        return device_->read_at(chunk.offset + skip, dst);
    }
    const bool whole = dst.size() == plain_size;
    const MutableByteSpan work = scratch.get(chunk.stored_size + (whole ? 0 : plain_size));
    const MutableByteSpan packed = work.first(chunk.stored_size);
    HAKO_TRY(device_->read_at(chunk.offset, packed));
    if (whole) {
        lz4_decompress(packed, dst); // 呼び出し側のメモリへ、直接展開する
        return {};
    }
    const MutableByteSpan plain = work.subspan(chunk.stored_size, plain_size);
    lz4_decompress(packed, plain);
    std::memcpy(dst.data(), plain.data() + skip, dst.size());
    return {};
}
```

`read_chunk`には、3つの経路があります。

- **無圧縮**：必要な部分だけを、呼び出し側のメモリへ直接読む
- **圧縮されていて、全体が必要**：圧縮データを読み、呼び出し側のメモリへ直接展開する
- **圧縮されていて、一部が必要**：一時的な場所へ展開し、必要な部分を写す

ファイル全体を一度に読むと、3番目の経路は通りません。余分なコピーは起きないことになります。

## テスト

チャンクを100バイトにして、いろいろな位置と長さで読みます。

`code/ch23/tests/archive_test.cpp`（抜粋）：

```cpp
HAKO_TEST("archive: compressed files can be read from any position") {
    std::string text; // 1,000バイト。1チャンク100バイトなら10個
    for (int i = 0; i < 100; ++i) {
        text += std::format("line {:03}..", i / 5);
    }
    const auto memory = std::make_shared<MemoryDevice>();
    ArchiveWriter writer(*memory, {.chunk_size = 100});
    CHECK(writer.add(path("text"), std::as_bytes(std::span(text))).has_value());
    CHECK(writer.add(path("tail"), std::as_bytes(std::span(text).first(101))).has_value());
    CHECK(writer.finish().has_value());
    const auto device = std::make_shared<hako::CountingDevice>(*memory);
    const auto fs = ArchiveFs::mount(device).value();
    CHECK(fs->locate("text"_vp)->size < 800);

    for (std::size_t offset = 0; offset <= text.size(); offset += 7) {
        for (const std::size_t size : {1u, 99u, 100u, 101u, 250u, 1000u}) {
            CHECK_EQ(read(*fs, "text"_vp, offset, size), text.substr(offset, size));
        }
    }
    CHECK_EQ(read(*fs, "tail"_vp), text.substr(0, 101)); // 最後のチャンクは1バイト

    device->stats = {};
    CHECK_EQ(read(*fs, "text"_vp, 250, 1), text.substr(250, 1));
    CHECK_EQ(device->stats.reads, 1u); // 1バイトのために、1チャンクを読む
    device->stats = {};
    CHECK_EQ(read(*fs, "text"_vp, 199, 2), text.substr(199, 2));
    CHECK_EQ(device->stats.reads, 2u); // 境目をまたぐと2チャンク
}
```

境目のちょうど前後が入るように、長さには99、100、101を含めました。要求の回数も数え、1バイトのために余分なチャンクを読んでいないことを確かめます。

縮まないデータが、そのまま入ることも確かめます。

`code/ch23/tests/archive_test.cpp`（抜粋）：

```cpp
HAKO_TEST("archive: data that does not shrink is stored as is") {
    std::string noise;
    std::uint64_t state = 1;
    for (int i = 0; i < 300; ++i) {
        state = state * 6364136223846793005 + 1;
        noise += static_cast<char>(state >> 56);
    }
    const auto memory = build({{"noise", noise}});
    const auto device = std::make_shared<hako::CountingDevice>(*memory);
    const auto fs = ArchiveFs::mount(device).value();
    CHECK_EQ(fs->locate("noise"_vp)->size, 300u);
    device->stats = {};
    CHECK_EQ(read(*fs, "noise"_vp, 100, 7), noise.substr(100, 7));
    CHECK_EQ(device->stats.read_bytes, 7u); // 必要な分だけを読む
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe archive:
```

```text
[ ok ] archive: files can be read back
[ ok ] archive: directories can be listed
[ ok ] archive: an empty archive is valid
[ ok ] archive: paths that cannot coexist are rejected
[ ok ] archive: the number of requests does not depend on the number of files
[ ok ] archive: damage is found where it is checked
[ ok ] archive: deep and wide directories
[ ok ] archive: compressed files can be read from any position
[ ok ] archive: data that does not shrink is stored as is
9 run, 0 failed
```

## 大きさを変えて測る

1 MiBのファイル24個を入れたアーカイブで、2種類の読み方を測ります。全体を1回ずつ読む場合と、無作為な位置から4 KiBだけを読む場合です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe chunk-size --rounds 9
```

文字の表（table）の結果です。

| チャンク | アーカイブの大きさ | 全体を読む | 4 KiBを読む | 4 KiBのために読んだ量 |
|---|---:|---:|---:|---:|
| 無圧縮 | 100.0% | 1,868 MB/s | 5.1 µs | 4,096 |
| 4 KiB | 38.5% | 2,046 MB/s | 8.6 µs | 3,123 |
| 16 KiB | 35.4% | 2,292 MB/s | 11.8 µs | 7,201 |
| 64 KiB | 34.7% | 2,245 MB/s | 32.6 µs | 23,743 |
| 256 KiB | 34.4% | 2,278 MB/s | 115 µs | 90,089 |
| 1 MiB | 34.3% | 2,306 MB/s | 438 µs | 359,494 |

頂点データ（mesh）の結果です。

| チャンク | アーカイブの大きさ | 全体を読む | 4 KiBを読む |
|---|---:|---:|---:|
| 無圧縮 | 100.0% | 1,889 MB/s | 4.9 µs |
| 4 KiB | 55.2% | 1,702 MB/s | 9.0 µs |
| 16 KiB | 52.9% | 1,952 MB/s | 13.7 µs |
| 64 KiB | 51.3% | 2,168 MB/s | 34.1 µs |
| 256 KiB | 50.7% | 2,269 MB/s | 112 µs |

この環境での、Windowsの9周の中央値です。`StdFileDevice`を使い、データはページキャッシュに載っています。

4 KiBを読む時間は、チャンクの大きさにほぼ比例して延びます。一方、大きさの縮み方は、16 KiBを超えるとあまり変わりません。

64 KiBを既定値にします。16 KiBと比べると縮み方の差はわずかですが、チャンクの表が4分の1で済み、要求の回数も減ります。細かく分けて読むファイルが多いゲームなら、16 KiBが有力です。

### 圧縮すると遅くなる場合

同じ測定を、参考としてWSL2のUbuntuでも行いました。文字の表を全体で読む速さは、無圧縮が9,645 MB/s、64 KiBの圧縮が3,393 MB/sでした。**圧縮したほうが、約3分の1の速さになっています。**

データがすでにメモリにあり、読み込みがほとんどメモリのコピーで済むからです。読む量を減らしても得がなく、展開の時間だけが加わりました。Windowsで圧縮が少し速かったのは、`std::fstream`の読み込みがもともと遅く、読む量を減らす効果が残ったためです。

圧縮で速くなるかどうかは、読み込みと展開のどちらが遅いかで決まります。ドライブから読む場合や、展開を複数のスレッドで行う場合の結果は、これとは変わります。後者は第37章で測ります。

配布量を減らす効果は、どの環境でも変わりません。

## 設計を振り返る

**チャンクの大きさを、ファイルごとに変える設計もあります。** 少しずつ再生する音声は小さく、一度に読むモデルは大きく区切ります。項目ごとに大きさを書けば実現できます。本書は、アーカイブ全体で1つの値にして、割り算と表を簡単にしました。

**圧縮しないほうがよいファイルもあります。** 専用の形式で圧縮済みのファイルは、試すだけ時間の無駄です。作成ツールで拡張子を見て省けば、作成が速くなります。

**一部だけを何度も読むと、同じチャンクを何度も展開します。** 64 KiBのファイルを4 KiBずつ16回に分けて読むと、同じチャンクを16回展開します。第32章で、展開した結果を覚えておくキャッシュを作ります。

残っている制約です。

- `crc`を書いたが、確かめる道具がない（第24章）
- 形式の番号が、まだ開発中を示す0のまま（第24章）
- チャンクを順に1個ずつ展開する（第37章）

## 演習

1. **確認**：`chunk_size`が65,536、ファイルの大きさが200,000バイトのとき、チャンクは何個ですか。位置131,000から200バイトを読むと、どのチャンクを何バイトずつ使いますか。
2. **改造**：拡張子が`.png`と`.ogg`のファイルは、圧縮を試さずに書くようにしてください。変更前と、できあがるアーカイブに違いは出ますか。
3. **設計**：チャンクの大きさを、ファイルごとに変えられる形式を考えてください。どの表に何を加え、`read`の計算はどう変わりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [LZ4 Block Format Description](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)
