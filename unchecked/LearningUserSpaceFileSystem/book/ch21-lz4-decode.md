# 第21章　LZ4ブロック形式の展開

## この章で作るもの

アーカイブに入れるデータを、圧縮して小さくします。圧縮したデータは、読むときに元に戻さなければなりません。この処理を**展開（decompression）**と呼びます。

この章では、広く使われている圧縮形式LZ4の展開を、公開されている仕様から作ります。圧縮する側は次章で、アーカイブに組み込むのは第23章です。

展開を先に作るのは、こちらのほうが簡単で、ゲームの実行中に使うのもこちらだけだからです。

## 問題：小さくしても、戻すのが遅ければ損をする

圧縮の目的は2つあります。配布するデータを小さくすることと、ドライブから読む量を減らして速く読むことです。

後者には条件があります。1 GBを毎秒2 GBのドライブから読むと、0.5秒です。半分に圧縮すれば0.25秒で読めます。ただし、展開に0.25秒より長くかかれば、合計では遅くなります。1 GBを0.25秒で展開するには、毎秒4 GBの速さが必要です。

よく縮む形式ほど、展開は遅くなる傾向があります。LZ4は、縮み方をほどほどに抑え、展開の速さを優先した形式です。展開がほとんどメモリのコピーだけで済むように設計されています。

## 考え方：コピーの指示書

LZ4のデータは、2種類のコピーの繰り返しです。

- **リテラル（literal）**：圧縮データの中にあるバイト列を、そのまま写す
- **一致（match）**：すでに書き終えた出力の、少し前の部分をもう一度写す

次の25バイトで考えます。

```text
hako hako hako hako hako!
```

最初の`hako `（空白を含む5バイト）は、そのまま書くしかありません。その後は、「5バイト前から15バイト分」を写せば`hako hako hako `ができます。最後の5バイト`hako!`は、またそのまま書きます。

圧縮したデータは14バイトです。LZ4の作者が公開しているライブラリliblz4で圧縮し、同じ結果になることを確かめました。

| 位置 | バイト | 意味 |
|---:|---|---|
| 0 | `5b` | トークン。リテラル5個、一致の長さは11 + 4 = 15 |
| 1 | `68 61 6b 6f 20` | リテラル`hako ` |
| 6 | `05 00` | 5バイト前から写す |
| 8 | `50` | トークン。リテラル5個 |
| 9 | `68 61 6b 6f 21` | リテラル`hako!` |

### 1組の並び

ブロックは、次の組の繰り返しです。

```mermaid
flowchart LR
    t["トークン<br/>1バイト"] --> l1["リテラルの長さの<br/>続き（あれば）"] --> l["リテラル"] --> o["オフセット<br/>2バイト"] --> m["一致の長さの<br/>続き（あれば）"]
```

トークンの上位4ビットがリテラルの長さ、下位4ビットが一致の長さから4を引いた値です。3バイト以下の一致は、指示を書くほうが長くなるので使いません。

4ビットで表せるのは15までです。値が15なら、続きのバイトを足します。続きが255なら、さらに次のバイトも足します。長さ15は「15と、続きの0」です。長さ270は「15、255、0」になります。

最後の組には、オフセット以降がありません。圧縮データの終わりが、展開の終わりです。

### コピー元とコピー先が重なる

先ほどの例では、5バイト前から15バイトを写しました。コピーを始める時点では、コピー元は5バイトしか書かれていません。残りの10バイトは、**いま書いたばかりのデータ**です。

1バイトずつ前から写せば、正しく繰り返しになります。しかし、`std::memcpy`は、コピー元とコピー先が重なってはいけません。ここが実装で最も間違えやすい所です。

## 実装

`code/ch21`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/lz4.hpp`、`src/lz4.cpp` | 展開 |
| `tests/lz4_test.cpp`、`tests/lz4_blocks.hpp` | テストと、テスト用のブロックを作る道具 |
| `bench/lz4_speed.*` | 測定 |

`code/ch21/include/hako/lz4.hpp`：

```cpp
#pragma once
// LZ4ブロック形式。1個のブロックだけを扱い、ファイル用のフレーム形式は扱わない。
#include "hako/bytes.hpp"

namespace hako {

// [任意] dstの大きさは、展開後の大きさちょうど。メモリは確保しない。
// packedは正しいデータだと仮定する。壊れたデータを渡すと、範囲の外を読み書きすることがある
void lz4_decompress(ByteSpan packed, MutableByteSpan dst);

} // namespace hako
```

展開後の大きさは、LZ4のブロックには書かれていません。アーカイブの目次が覚えておき、呼び出す側が、ちょうどの大きさのメモリを用意します。

### 段階1：長さを読む

`code/ch21/src/lz4.cpp`（抜粋）：

```cpp
// 4ビットに入りきらない長さの続きを読む。255が続く間は足し続ける
std::size_t read_length(const std::byte*& in, std::size_t length) {
    if (length == 15) {
        unsigned more = 0;
        do {
            more = std::to_integer<unsigned>(*in++);
            length += more;
        } while (more == 255);
    }
    return length;
}
```

### 段階2：速く写す

仕様を素直に書くと、1バイトずつ写すループになります。ほとんどのコピーは十数バイトなので、1回の無駄が大きく響きます。

`code/ch21/src/lz4.cpp`（抜粋）：

```cpp
// 16バイトの固定長なら、コンパイラが1〜2個の命令に置き換える
void copy16(std::byte* to, const std::byte* from) {
    std::byte block[16];
    std::memcpy(block, from, 16);
    std::memcpy(to, block, 16);
}
```

長さが分からない`std::memcpy`は、関数の呼び出しと、長さによる場合分けを伴います。16バイトと決まっていれば、1〜2個の命令で終わります。

`code/ch21/src/lz4.cpp`（抜粋）：

```cpp
// 書いたばかりのデータをコピーする。コピー元とコピー先は重なっていてもよい
void copy_match(std::byte* out, std::size_t offset, std::size_t length, const std::byte* out_end) {
    const std::byte* match = out - offset;
    if (offset >= 16 && static_cast<std::size_t>(out_end - out) >= length + 15) {
        for (std::size_t i = 0; i < length; i += 16) {
            copy16(out + i, match + i); // 最大15バイト余分に書く。すぐ後の処理が上書きする
        }
        return;
    }
    // offset個で1周期の繰り返し。書いた分もコピー元に使い、1回の量を倍々に増やす
    for (std::size_t done = 0; done < length;) {
        const std::size_t count = std::min(offset + done, length - done);
        std::memcpy(out + done, match, count);
        done += count;
    }
}
```

工夫は2つあります。

**余分に書く。** 出力の残りに余裕があれば、16バイト単位で写し、はみ出した分は気にしません。次の処理が、正しい内容で上書きします。出力の終わりが近いときは、この方法を使いません。範囲の外に書いてしまうからです。

**倍々に増やす。** オフセットが16未満なら、重なりに注意が要ります。5バイトの繰り返しなら、最初に5バイト写すと10バイトの正しい繰り返しができます。次は10バイト、その次は20バイトを一度に写せます。

### 段階3：組み立てる

`code/ch21/src/lz4.cpp`（抜粋）：

```cpp
void lz4_decompress(ByteSpan packed, MutableByteSpan dst) {
    const std::byte* in = packed.data();
    const std::byte* const in_end = in + packed.size();
    std::byte* out = dst.data();
    std::byte* const out_end = out + dst.size();
    for (;;) {
        const auto token = std::to_integer<unsigned>(*in++);

        // 1. そのまま写す部分
        std::size_t literals = token >> 4;
        if (literals < 15 && in_end - in >= 16 && out_end - out >= 16) {
            copy16(out, in); // 長さによらず16バイト写し、必要な分だけ進む
        } else {
            literals = read_length(in, literals);
            assert(static_cast<std::size_t>(in_end - in) >= literals);
            assert(static_cast<std::size_t>(out_end - out) >= literals);
            if (literals > 0) {
                std::memcpy(out, in, literals);
            }
        }
        in += literals;
        out += literals;
        if (in == in_end) {
            break; // 最後の組には、後半がない
        }

        // 2. 前に書いた内容の繰り返し
        const std::size_t offset =
            std::to_integer<std::size_t>(in[0]) | std::to_integer<std::size_t>(in[1]) << 8;
        in += 2;
        const std::size_t length = read_length(in, token & 15) + 4;
        assert(offset > 0 && static_cast<std::size_t>(out - dst.data()) >= offset);
        assert(static_cast<std::size_t>(out_end - out) >= length);
        copy_match(out, offset, length, out_end);
        out += length;
    }
    assert(out == out_end);
}
```

壊れたデータへの備えは、`assert`だけです。Releaseビルドでは何も確かめません。アーカイブは自分たちのツールが作ったもの、という前提に立っているからです。インターネットから受け取ったデータをそのまま渡すと、メモリを壊されるおそれがあります。その場合に必要な検査は、付録Gで示します。

## テスト

圧縮する側がまだないので、3種類のデータを使います。

1つ目は、手で書いた小さなブロックです。上の例のほか、長さが15と270になる境目を確かめます。

2つ目は、liblz4で圧縮したデータです。自分の読み間違いは、自分で作ったデータでは見つかりません。

`code/ch21/tests/lz4_test.cpp`（抜粋）：

```cpp
HAKO_TEST("lz4: a block made by the reference implementation") {
    const auto packed = from_hex(
        "f01074686520717569636b2062726f776e20666f78206a756d7073206f766572201f00916c617a7920646f67"
        "2e0e000c2d007f6e6170732e20300100ff19902074686520656e642e");
    CHECK_EQ(decompress(packed, 380),
             "the quick brown fox jumps over the lazy dog. the quick brown fox naps. " +
                 std::string(300, '0') + " the end.");
}
```

3つ目は、正しいブロックを無作為に3,000個組み立てたものです。`tests/lz4_blocks.hpp`が、圧縮データと正解を同時に作ります。

`code/ch21/tests/lz4_test.cpp`（抜粋）：

```cpp
HAKO_TEST("lz4: random valid blocks") {
    Lz4BlockMaker maker(1);
    for (std::size_t i = 0; i < 3000; ++i) {
        const Lz4Block block = maker.make(i % 40, i % 7 == 0 ? 600 : 20, i % 5 == 0 ? 600 : 24);
        // 前後に目印を置き、範囲の外に書いていないことを確かめる
        std::vector<std::byte> out(block.plain.size() + 32, std::byte{0xAA});
        hako::lz4_decompress(block.packed, std::span(out).subspan(16, block.plain.size()));
        CHECK(std::ranges::equal(std::span(out).subspan(16, block.plain.size()), block.plain));
        for (std::size_t k = 0; k < 16; ++k) {
            CHECK(out[k] == std::byte{0xAA} && out[out.size() - 1 - k] == std::byte{0xAA});
        }
    }
}
```

前後に目印を置いているのは、余分に書いた分が範囲をはみ出していないかを見るためです。AddressSanitizerを有効にした構成でも成功しました。

```powershell
.\out\msvc\tests\Release\hako-tests.exe lz4:
```

```text
[ ok ] lz4: the example in the book
[ ok ] lz4: a block made by the reference implementation
[ ok ] lz4: small and empty blocks
[ ok ] lz4: random valid blocks
4 run, 0 failed
```

## 速さを測る

1バイトずつ写す素直な実装と比べます。

```powershell
.\out\msvc\bench\Release\hako-bench.exe lz4-speed
```

| データ | 方法 | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---|---:|---:|
| 短いコピーが多い | 1バイトずつ | 1.3 GB/s | 2.0 GB/s |
| | `lz4_decompress` | 2.3 GB/s | 4.8 GB/s |
| 長いコピーが多い | 1バイトずつ | 2.9 GB/s | 7.7 GB/s |
| | `lz4_decompress` | 14.3 GB/s | 12.2 GB/s |

展開後のデータ量で数えた、1個のスレッドの速さです。15回の中央値で、データは約50〜60 KB、すべてCPUのキャッシュに載っています。無作為に組み立てたブロックなので、CPUが次の動作を予測しにくい、厳しい条件です。

速さは、データの性質で6倍も変わりました。1回に写す量が多いほど、指示を読み取る手間の割合が減るからです。本物に近いデータでの速さは、次章で圧縮器ができてから測ります。

## 設計を振り返る

**既存のライブラリを使うべき場面は多くあります。** liblz4は、長年使われて最適化されています。製品で使うなら、まずそちらを検討してください。本書が自作するのは、外部ライブラリを使わないという方針と、仕組みを知るためです。形式は同じなので、後から差し替えられます。

**もっと縮む形式もあります。** Zstandardや、ゲーム機メーカーが用意する専用の形式です。LZ4は一致とリテラルをそのまま並べますが、それらは出現の多い値を短く表す処理を加え、さらに縮めます。配布量が最も大切で、展開を担当するハードウェアや、余っているCPUがあるなら、そちらが勝ちます。

残っている制約です。

- 圧縮する側がない（第22章）
- 途中から展開できない。最後の1バイトが欲しくても、先頭から展開する必要がある（第23章）
- 1個のスレッドでしか展開しない（第37章）

## 演習

1. **確認**：`20 61 62 02 00 a0 63 64 65 66 67 68 69 6a 6b 6c`を手で展開してください。展開後は何バイトですか。
2. **改造**：トークンが示すリテラルの長さと一致の長さを集計し、ブロックの中身を表示するプログラムを作ってください。
3. **設計**：展開したデータを、画面のテクスチャのように別の装置から見えるメモリへ直接書くと、とても遅くなることがあります。一致のコピーが出力を読み返すことから、理由と対策を考えてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [LZ4 Block Format Description](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)（形式の公式な説明）
