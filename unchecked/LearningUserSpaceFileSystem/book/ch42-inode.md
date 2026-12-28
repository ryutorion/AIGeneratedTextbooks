# 第42章　inodeとファイルの中身

## この章で作るもの

ファイルの大きさと、中身がどのブロックにあるかを記録します。1つのファイルにつき1つ作る、この記録を**inode**と呼びます。

- 128バイトのinodeと、それを並べた表
- 中身を、空いているブロックに書く
- 細切れになったファイルも扱う

名前は、まだ付きません。この章のファイルは、0番、1番といった番号で呼びます。

## 問題：中身は書けるが、二度と見つけられない

前章の`allocate`で5個のブロックをもらい、そこにデータを書いたとします。`write_back`すれば、ビットマップに「使用中」と残ります。

次に起動したとき、そのブロックが使用中だということは分かります。しかし、何が入っているのか、何バイトが有効なのか、ほかのどのブロックとつながっているのかは、分かりません。

## 考え方

### 場所の記録のしかた

ファイルの中身は、空いているブロックに分かれて入ります。場所を記録する方法は、大きく2つあります。

- **1ブロックずつ番号を並べる**：1 MiBのファイルなら、256個の番号が要る
- **続いた範囲で記録する**：「100番から256個」の1組で済む

後のほうを**エクステント（extent）**と呼びます。前章で`Extent`という名前を使ったのは、このためです。

前章の割り当ては、続いた場所を優先します。多くのファイルは、エクステント1個で収まるはずです。

### inodeの形

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u32 | kind | 0なら空き、1ならファイル |
| 4 | u32 | extent_count | エクステントの数 |
| 8 | u64 | size | 中身のバイト数 |
| 16 | {u32, u32}[13] | extents | 始まりのブロックと、個数 |
| 120 | u32 | overflow | 14個目からを並べたブロック。なければ0 |
| 124 | u32 | reserved | 0 |

128バイトなので、1ブロックに32個入ります。これを並べた**inode表**を、ビットマップの後ろに置きます。

```text
[スーパー][写し][ビットマップ][inode表][データ                 ]
```

inodeの数は、初期化のときに決めます。既定は512個、16ブロックです。

### 13個で足りないとき

空きが細切れになると、1つのファイルが多くのエクステントに分かれます。14個目からは、別のブロックに並べ、inodeにはその場所を書きます。

1ブロックに512個入るので、合わせて525個まで記録できます。それでも足りなければ、`no_space`にします。平均で8 KiBずつに分かれた4 MiBのファイルでも、512個です。

## 実装

`code/ch42`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_format.hpp` | `Inode`と、inode表の位置 |
| `include/hako/save_volume.hpp`、`src/save_volume.cpp` | inodeと、中身の読み書き |
| `examples/save_demo.cpp` | inodeのバイト列を表示する |

### 段階1：inodeを読み書きする

`code/ch42/include/hako/save_format.hpp`（抜粋）：

```cpp
// ファイル1個の大きさと、中身の場所。名前は持たない
struct Inode {
    InodeKind kind;
    std::uint32_t extent_count;
    std::uint64_t size;
    std::array<Extent, 13> extents;
    std::uint32_t overflow; // 14個目からのExtentを並べたブロック。なければ0
    std::uint32_t reserved;
};
```

`code/ch42/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::set_inode(std::uint32_t number, const Inode& inode) {
    assert(number < inode_count());
    const auto block = edit(super_.inode_start + number / inodes_per_block);
    HAKO_TRY(block);
    std::memcpy(block->data() + number % inodes_per_block * sizeof(Inode), &inode, sizeof(Inode));
    return {};
}
```

番号から、どのブロックの何バイト目かを計算します。書き換えは`edit`を通すので、`write_back`までは保存先に届きません。

### 段階2：中身を書く

`code/ch42/src/save_volume.cpp`（抜粋）：

```cpp
Result<Inode> SaveVolume::write_contents(ByteSpan contents) {
    Inode inode{};
    inode.kind = InodeKind::file;
    inode.size = contents.size();
    std::vector<Extent> places;
    for (std::uint32_t left = blocks_for(contents.size(), save_block); left > 0;) {
        const auto place = allocate(left);
        HAKO_TRY(place);
        left -= place->count;
        places.push_back(*place);
        const auto part =
            contents.first(std::min(contents.size(), std::size_t{place->count} * save_block));
        HAKO_TRY(device_->write_at(position_of(place->start), part));
        contents = contents.subspan(part.size());
    }
    const std::size_t inside = std::min(places.size(), inode.extents.size());
    std::copy_n(places.begin(), inside, inode.extents.begin());
    const auto rest = std::span(places).subspan(inside);
    if (rest.size() > overflow_extents) {
        return fail(Error::no_space); // 細切れになりすぎている
    }
    if (!rest.empty()) {
        const auto block = allocate(1);
        HAKO_TRY(block);
        inode.overflow = block->start;
        std::memcpy(create(block->start).data(), rest.data(), rest.size_bytes());
    }
    inode.extent_count = static_cast<std::uint32_t>(places.size());
    return inode;
}
```

中身だけは、`changed_`にためず、保存先へ直接書きます。書く先は、今まで空いていたブロックです。途中で止まっても、使用中のデータを壊しません。大きなファイルを、もう一度メモリに写さずに済みます。

エクステントの続きを置くブロックは、`create`で用意します。管理情報なので、こちらは`changed_`に入ります。

### 段階3：場所を取り出す

`code/ch42/src/save_volume.cpp`（抜粋）：

```cpp
Result<std::vector<Extent>> SaveVolume::extents(const Inode& inode) {
    const auto valid = [&](std::uint32_t start, std::uint32_t count) {
        return start >= super_.data_start && start < super_.block_count &&
               count <= super_.block_count - start;
    };
    const auto inside = static_cast<std::uint32_t>(inode.extents.size());
    if (inode.extent_count > inside + overflow_extents) {
        return fail(Error::corrupt);
    }
    std::vector<Extent> places(inode.extent_count);
    std::copy_n(inode.extents.begin(), std::min(inode.extent_count, inside), places.begin());
    if (inode.extent_count > inside) {
        if (!valid(inode.overflow, 1)) {
            return fail(Error::corrupt);
        }
        const auto block = view(inode.overflow);
        HAKO_TRY(block);
        const auto rest = std::span(places).subspan(inside);
        std::memcpy(rest.data(), block->data(), rest.size_bytes());
    }
    std::uint64_t blocks = 0;
    for (const Extent& place : places) {
        if (!valid(place.start, place.count)) {
            return fail(Error::corrupt);
        }
        blocks += place.count;
    }
    if (blocks != inode.size / save_block + (inode.size % save_block != 0)) {
        return fail(Error::corrupt);
    }
    return places;
}
```

ここでは、場所がイメージの範囲に収まっているかを調べます。アーカイブの読み込みでは、この種の検査をしませんでした。作った後で変わらないファイルだからです。

セーブ用のイメージは、書き換えている途中で止まることがあります。悪意がなくても、おかしな値が残りえます。場所を取り出すのは、ファイルを開くときの1回だけで、読むたびには調べません。

### 段階4：読む、返す

`code/ch42/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::read(std::span<const Extent> extents, std::uint64_t offset,
                        MutableByteSpan dst) {
    for (const Extent& place : extents) {
        if (dst.empty()) {
            break;
        }
        const std::uint64_t size = std::uint64_t{place.count} * save_block;
        if (offset >= size) {
            offset -= size;
            continue;
        }
        const MutableByteSpan part =
            dst.first(static_cast<std::size_t>(std::min<std::uint64_t>(dst.size(), size - offset)));
        HAKO_TRY(device_->read_at(position_of(place.start) + offset, part));
        dst = dst.subspan(part.size());
        offset = 0;
    }
    return {};
}
```

`code/ch42/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::release(Extent extent) {
    const auto forget = [&](std::map<std::uint32_t, Block>& blocks) {
        blocks.erase(blocks.lower_bound(extent.start),
                     blocks.lower_bound(extent.start + extent.count));
    };
    forget(cached_); // 次に使う人が、直接書くかもしれない
    forget(changed_);
    return mark(extent, false);
}
```

解放したブロックの写しは、`cached_`から消します。次にファイルの中身として使われると、保存先へ直接書かれるので、写しが古くなるからです。

### 段階5：バイト列を見る

10,000バイトと100バイトのファイルを作り、inodeの先頭32バイトを表示します。

```powershell
.\out\msvc\examples\Release\save-demo.exe
```

```text
inode 0
00000000  01 00 00 00 01 00 00 00 10 27 00 00 00 00 00 00  .........'......
00000010  13 00 00 00 03 00 00 00 00 00 00 00 00 00 00 00  ................
inode 1
00000000  01 00 00 00 01 00 00 00 64 00 00 00 00 00 00 00  ........d.......
00000010  16 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
```

inode 0は、`10 27`（10,000バイト）が、`13`（19番）から3ブロックに入っています。inode 1は、22番から1ブロックです。

## テスト

細切れの場所を、わざと作って試します。

`code/ch42/tests/save_volume_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save volume: a badly fragmented file") {
    const auto device = std::make_shared<MemoryDevice>();
    CHECK(SaveVolume::format(*device, {.block_count = 200, .inode_count = 32}).has_value());
    auto volume = SaveVolume::mount(device).value();
    const std::uint32_t total = volume.free_blocks().value();
    const auto all = volume.allocate(total).value();
    for (std::uint32_t i = 0; i < 80; i += 2) {
        CHECK(volume.release({all.start + i, 1}).has_value()); // 1個おきに空ける
    }
    const auto data = bench::make_content(bench::Content::noise, 30 * 4096, 1);
    const auto inode = volume.write_contents(data).value();
    CHECK_EQ(inode.extent_count, 30u);
    CHECK(inode.overflow != 0);
    CHECK_EQ(volume.free_blocks().value(), 40u - 31);
    std::vector<std::byte> read(data.size());
    CHECK(volume.read(volume.extents(inode).value(), 0, read).has_value());
    CHECK(read == data);
    CHECK(volume.release_contents(inode).has_value());
    CHECK_EQ(volume.free_blocks().value(), 40u);
    CHECK(volume.write_contents(std::vector<std::byte>(41 * 4096)).error() == Error::no_space);
}
```

30個のブロックに分かれたファイルが、エクステントの続き用に1個を加えた、31個のブロックを使いました。

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save volume:"
```

```text
[ ok ] save volume: format, then mount
[ ok ] save volume: one damaged superblock is survivable
[ ok ] save volume: an interrupted format leaves the old image, the new one, or none
[ ok ] save volume: reject what is not a save image
[ ok ] save volume: allocate, release and allocate again
[ ok ] save volume: changes stay in memory until written back
[ ok ] save volume: a bitmap of more than one block
[ ok ] save volume: files survive a remount
[ ok ] save volume: a badly fragmented file
[ ok ] save volume: an inode that points outside the image
10 run, 0 failed
```

## 設計を振り返る

**inodeの数に上限があります。** 512個を使い切ると、ブロックが空いていても、ファイルを作れません。inode表を伸ばせるようにする方法もありますが、表そのものの場所を管理する仕組みが要ります。セーブデータなら、初めに多めに決めておけば足ります。

**小さなファイルも、1ブロックを使います。** 100バイトのファイルが4 KiBを占めます。中身をinodeの中に直接入れる設計なら、この無駄はなくなります。本書では、読む経路を1つに保つことを優先しました。

**一部分だけの書き換えはできません。** `write_contents`は、いつも全体を新しい場所に書きます。セーブデータは小さく、毎回全部を作り直すゲームが多いので、これで足ります。この性質は、第44章で役に立ちます。

**エクステントの上限は、実用的に決めました。** 続きのブロックをさらにつなげば、上限はなくなります。その代わり、たどる処理と、壊れたときの調べ方が複雑になります。

## 演習

1. **確認**：20,000バイトのファイルが、空きの都合で、3個と2個のブロックに分かれました。`extent_count`と`size`はいくつですか。使っているのに、中身のない部分は何バイトですか。
2. **改造**：108バイト以下のファイルを、inodeの`extents`と`overflow`の場所に直接入れるようにしてください。それを区別する印は、どこに置きますか。
3. **設計**：プレイの記録を、少しずつ末尾に足していくファイルがあります。`write_contents`のままだと、何が無駄ですか。追記の機能を作るなら、どこを変えますか。

解答例は[付録E](appendix-e.md)にあります。
