# 第40章　スーパーブロック

## この章で作るもの

第7部では、セーブデータを書き込むファイルシステム`SaveFs`を作ります。アーカイブと違い、ゲームが動いている間に何度も書き換えます。電源が落ちても壊れないことが、最も大切な目標です。

この章では、空のイメージを作り、開くところまでを行います。

- イメージを4 KiBのブロックに区切る
- 全体の形を記録した**スーパーブロック（superblock）**を、2か所に置く
- 途中で止まった初期化を、完成したイメージと間違えない

## 問題：アーカイブの形では、書き換えられない

いちばん簡単なセーブの方法は、ファイルを開いて、上から書き直すことです。

```text
std::ofstream out("save.dat", std::ios::binary); // 開いた時点で、前の中身は消えている
out.write(data, size);                           // ここで電源が落ちたら……
```

`std::ofstream`は、既定では開いたときにファイルを空にします。書いている途中で止まれば、新しいセーブは書きかけ、前のセーブはもうない、という状態になります。

別の名前で書いてから、名前を変える方法もあります。多くのゲームは、これで十分です。第50章で、`SaveFs`と比べます。複数のファイルをそろえて更新したいときや、名前の変更が安全でない環境に対応したいときに、限界が来ます。

では、アーカイブに書き加える形はどうでしょうか。第16章のアーカイブは、目次が末尾にあり、データはすき間なく並んでいます。1個のファイルが少し大きくなるだけで、後ろの全部を動かすことになります。

書き換えるイメージには、別の形が要ります。

## 考え方

### 決まった大きさの箱に区切る

イメージ全体を、4 KiBの**ブロック（block）**に区切ります。読み書きも、場所の割り当ても、ブロックの単位で行います。

ファイルが大きくなったら、空いているブロックを足します。隣が使われていても、離れた場所のブロックを使えばよいので、ほかのファイルを動かす必要はありません。

4 KiBを選んだのは、多くのSSDとファイルシステムが、この単位で動いているからです。1バイトを書き換えるだけでも、内部では4 KiB以上を書きます。ただし、値はイメージに記録する形式の一部であり、動かしている環境のページサイズが何であっても変わりません。

### スーパーブロック

イメージを開いたとき、最初に読むのがスーパーブロックです。ブロックがいくつあり、どの領域がどこから始まるかを書いておきます。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | magic | `HAKOSAV\0` |
| 8 | u32 | version | 1 |
| 12 | u32 | block_size | 4096 |
| 16 | u32 | block_count | 全体のブロック数 |
| 20 | u32 | data_start | ファイルの中身を置く領域の始まり |
| 24 | u32[9] | reserved | 0。次の章から、1つずつ使っていく |
| 60 | u32 | header_crc | 先頭60バイトのCRC32C |

アーカイブのヘッダーと同じ約束（第14章）に従うので、`read_header`がそのまま使えます。

### 2か所に置く

スーパーブロックが読めなければ、中のデータがすべて無事でも、たどり着けません。そこで、ブロック0とブロック1に、同じ内容を置きます。

```text
ブロック   0          1          2                          block_count
        [スーパー][  写し  ][  データ                          ]
```

4,096バイト離れているので、1か所が読めなくなっても、もう片方が残る見込みがあります。

### 書く順番

初期化の途中で止まることもあります。古いイメージの上に作り直しているときが、特に危険です。古いスーパーブロックと、新しいデータが混ざるかもしれません。

1. 古いスーパーブロックを2つとも消し、`flush`する
2. ほかの領域を書く（次の章から増える）
3. 新しいスーパーブロックを書き、`flush`する

最後の1回が届くまで、イメージとして認められません。**「完成の印を、最後に書く」**という考え方は、第46章のジャーナルでも使います。

## 実装

`code/ch40`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_format.hpp` | ディスク上の構造 |
| `include/hako/save_volume.hpp`、`src/save_volume.cpp` | 初期化とマウント |
| `examples/save_demo.cpp` | できたイメージを表示する |
| `tests/save_volume_test.cpp` | テスト |

`SaveVolume`は、1つのイメージをブロックの単位で扱うクラスです。ファイルの名前は知りません。名前を扱う`SaveFs`は、第43章でこの上に作ります。

### 段階1：構造体

`code/ch40/include/hako/save_format.hpp`（抜粋）：

```cpp
// ブロック0と1に、同じものを置く
struct SuperBlock {
    Magic magic;
    std::uint32_t version;
    std::uint32_t block_size;
    std::uint32_t block_count; // 全体のブロック数
    std::uint32_t data_start;  // ここから後ろが、ファイルの中身を置く領域
    std::array<std::uint32_t, 9> reserved;
    std::uint32_t header_crc;
};
```

### 段階2：初期化

`code/ch40/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::format(BlockDevice& device, const SaveOptions& options) {
    SuperBlock super{.magic = save_magic,
                     .version = save_version,
                     .block_size = save_block,
                     .block_count = options.block_count,
                     .data_start = 2,
                     .reserved = {},
                     .header_crc = 0};
    if (super.block_count <= super.data_start) {
        return fail(Error::invalid_argument);
    }
    HAKO_TRY(device.resize(position_of(super.block_count)));

    // 前のイメージのスーパーブロックを、先に消す
    const std::vector<std::byte> zeros(2 * save_block);
    HAKO_TRY(device.write_at(0, zeros));
    HAKO_TRY(device.flush());

    // スーパーブロックは最後に書く。これがそろって、初めてイメージとして認められる
    seal_header(super);
    HAKO_TRY(write_object(device, position_of(0), super));
    HAKO_TRY(write_object(device, position_of(1), super));
    return device.flush();
}
```

イメージの大きさは、初期化のときに決め、後から変えません。`resize`で最初に全部を確保しておけば、セーブの途中でドライブがいっぱいになる心配が減ります。

### 段階3：マウント

`code/ch40/src/save_volume.cpp`（抜粋）：

```cpp
Result<SaveVolume> SaveVolume::mount(std::shared_ptr<BlockDevice> device) {
    auto super = read_header<SuperBlock>(*device, position_of(0), save_magic, save_version);
    if (!super && super.error() != Error::bad_version) { // 版が違うなら、写しも同じはず
        super = read_header<SuperBlock>(*device, position_of(1), save_magic, save_version);
    }
    HAKO_TRY(super);
    if (super->block_size != save_block || position_of(super->block_count) > device->size()) {
        return fail(Error::bad_header);
    }
    return SaveVolume(std::move(device), *super);
}
```

1つ目が読めなければ、2つ目を使います。版が違うときは、2つ目を見ません。新しい版のゲームが作ったイメージを、古い版で開いた場合に当たります。

### 段階4：できたイメージを見る

```powershell
.\out\msvc\examples\Release\save-demo.exe
```

```text
16777216 bytes
00000000  48 41 4b 4f 53 41 56 00 01 00 00 00 00 10 00 00  HAKOSAV.........
00000010  00 10 00 00 02 00 00 00 00 00 00 00 00 00 00 00  ................
00000020  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
00000030  00 00 00 00 00 00 00 00 00 00 00 00 73 29 e4 cd  ............s)..
```

## テスト

初期化が途中で止まったときの状態を、止まる位置を1回ずつずらしながら、全部調べます。`StoppingDevice`は、第30章で使った部品です。

`code/ch40/tests/save_volume_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save volume: an interrupted format leaves the old image, the new one, or none") {
    for (std::size_t writes = 0;; ++writes) {
        const auto device = std::make_shared<MemoryDevice>();
        CHECK(SaveVolume::format(*device, {.block_count = 50}).has_value());
        StoppingDevice stopping(*device, writes);
        const bool finished = SaveVolume::format(stopping, {.block_count = 60}).has_value();
        const auto volume = SaveVolume::mount(device);
        if (volume) {
            // 前のイメージが見えてよいのは、消す書き込みが途中で切れて、写しが残ったときだけ
            CHECK_EQ(volume->super().block_count, writes == 0 ? 50u : 60u);
        }
        if (finished) {
            CHECK(volume.has_value());
            break;
        }
    }
}
```

最初の書き込みが半分で切れると、1つ目だけが消え、写しが残ります。このときは、前のイメージがそのまま見えます。ほかの領域にはまだ触っていないので、中身も無事です。

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save volume:"
```

```text
[ ok ] save volume: format, then mount
[ ok ] save volume: one damaged superblock is survivable
[ ok ] save volume: an interrupted format leaves the old image, the new one, or none
[ ok ] save volume: reject what is not a save image
4 run, 0 failed
```

## 設計を振り返る

**大きさは固定です。** 既定は16 MiBにしました。後から広げる機能は作りません。広げている途中で止まる場合まで考えると、仕組みが一気に複雑になるからです。必要になったら、大きなイメージを新しく作り、中身を写すほうが簡単です。

**写しは、隣に置きました。** ドライブの一部がまとめて読めなくなるような故障には、離れた場所に置くほうが強くなります。ただし、イメージの末尾に置くと、「末尾がどこか」を知るためにスーパーブロックが要ります。末尾が切れたイメージでは、場所も分かりません。

**スーパーブロックは、初期化の後で書き換えません。** よく書き換える場所に大切な情報を置くと、書き込みの途中で止まる機会が増えます。変わる情報は、別の場所に置きます。

**1つのイメージの中身は、1つのファイルとしてOSに見えます。** クラウド保存の仕組みは、ファイルの単位で写すものが多いので、16 MiBを毎回送ることになるかもしれません。使う仕組みの制限を、先に確かめてください。

## 演習

1. **確認**：`block_count`はu32で、1ブロックは4,096バイトです。イメージの大きさの上限は何バイトですか。
2. **改造**：2つのスーパーブロックのうち、片方だけが壊れていたら、もう片方から直すようにしてください。いつ書くのが安全ですか。
3. **設計**：あなたのゲームのセーブデータには、いくつのファイルが必要ですか。それぞれの大きさと、書き換える頻度を書き出し、`block_count`を決めてください。

解答例は[付録E](appendix-e.md)にあります。
