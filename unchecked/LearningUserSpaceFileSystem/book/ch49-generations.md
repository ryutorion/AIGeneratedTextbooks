# 第49章　セーブの世代管理

## この章で作るもの

ゲームから使う形に仕上げます。

- **トランザクション（transaction）**：いくつものファイルの変更を、ひとまとめに確定する
- **世代管理**：前のセーブを何回分か残し、最新のものが壊れていたら、前へ戻る
- 古い版のゲームが書いたセーブを、新しい版で読む方法

最後に、セーブ用イメージの形式をversion 1として固定します。

## 問題：ファイルは無事でも、セーブとしては壊れている

1回のセーブで、主人公のデータと、世界のデータの2つを書くとします。

```text
fs->write_file(player_path, player); // ここまでは確定した
// ← ここで電源が落ちた
fs->write_file(world_path, world);
```

2つのファイルは、どちらも壊れていません。しかし、主人公は「鍵を持っている」のに、世界では「宝箱がまだ開いていない」という、ありえない組み合わせになりました。`hako-fsck`で調べても、問題は見つかりません。

もう1つの心配は、電源断ではない原因です。ゲームの間違いで、おかしな内容をきちんとセーブしてしまうことがあります。保存先の故障で、後から1バイト変わることもあります。最新の1つしか残っていなければ、遊んだ時間は戻りません。

## 考え方

### 変更をまとめる

ジャーナルは、いくつものブロックの変更をひとまとめに確定できます。これまでは、1つの操作ごとに確定していました。操作をいくつか行ってから、1回だけ確定すればよいのです。

- `begin`で始める
- `write_file`、`remove`、`rename`を何回か呼ぶ
- `commit`で確定する。呼ばずに捨てれば、何もなかったことになる

確定するまで、`Vfs`から読む側には、前の状態が見え続けます。

### 世代を残す

1回のセーブごとに、新しいディレクトリを作ります。

```text
slot1/
  00000003/  player.dat  world/forest.dat
  00000004/  player.dat  world/forest.dat
  00000005/  player.dat  world/forest.dat   ← 最新
```

「新しい世代を作る」ことと、「いちばん古い世代を消す」ことを、1つのトランザクションで行います。どこで電源が落ちても、完全な世代がそろっています。

読むときは、新しいものから順に、中身のCRCを確かめます。前章で、inodeに`data_crc`を加えておきました。壊れていれば、1つ前の世代を使います。

## 実装

`code/ch49`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_fs.hpp`、`src/save_fs.cpp` | `Transaction`、`remove_all`、`verify` |
| `include/hako/save_slot.hpp`、`src/save_slot.cpp` | 世代管理 |
| `tests/save_slot_test.cpp` | テスト |
| `examples/save_migration.cpp` | 古い版のセーブを読む例 |
| `examples/save_format_demo.cpp` | 形式を確かめるための表示 |

### 段階1：トランザクション

`code/ch49/include/hako/save_fs.hpp`（抜粋）：

```cpp
// ひとまとまりの変更。commitせずに捨てると、何もなかったことになる。
// どれかの操作が失敗したら、それからの操作とcommitは、全部同じ理由で失敗する。[単一]
class Transaction {
public:
    Transaction(Transaction&& other) noexcept
        : fs_(std::exchange(other.fs_, nullptr)), status_(other.status_) {}
    Transaction& operator=(Transaction&&) = delete;
    ~Transaction();

    // ファイルを作るか、全体を置き換える。途中のディレクトリがなければ、一緒に作る。
    // 名前は1つにつき120バイトまで
    Status write_file(const VPath& path, ByteSpan contents);
    // ファイルを消す。空になったディレクトリも消える
    Status remove(const VPath& path);
    // ファイルか、ディレクトリを中身ごと消す
    Status remove_all(const VPath& path);
    // ファイルかディレクトリの名前を変える。toがファイルなら置き換える
    Status rename(const VPath& from, const VPath& to);

    // 失敗したときの意味は、SaveVolume::commitと同じ。呼んだ後は、もう使えない
    Status commit();

private:
    friend class SaveFs;
    explicit Transaction(SaveFs& fs) : fs_(&fs) {}
    template <class Steps>
    Status run(Steps steps);

    SaveFs* fs_; // 終わったらnullptr
    Status status_;
};
```

途中の1つが失敗したら、それからの操作も`commit`も失敗させます。「3つのうち2つだけを確定する」という間違いが、起こらないようにするためです。

`code/ch49/src/save_fs.cpp`（抜粋）：

```cpp
template <class Steps>
Status Transaction::run(Steps steps) {
    assert(fs_);
    if (status_) {
        status_ = steps();
    }
    return status_;
}
```

`code/ch49/src/save_fs.cpp`（抜粋）：

```cpp
Status Transaction::commit() {
    HAKO_TRY(run([&] { return fs_->volume_.commit(); }));
    fs_->in_transaction_ = false;
    return std::exchange(fs_, nullptr)->load_files();
}
```

`code/ch49/src/save_fs.cpp`（抜粋）：

```cpp
Transaction::~Transaction() {
    if (fs_) { // 確定しなかったか、途中で失敗した
        fs_->volume_.discard();
        fs_->in_transaction_ = false;
    }
}
```

これまでの`SaveFs::write_file`などは、操作が1つだけのトランザクションになります。

`code/ch49/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::write_file(const VPath& path, ByteSpan contents) {
    Transaction transaction = begin();
    HAKO_TRY(transaction.write_file(path, contents));
    return transaction.commit();
}
```

### 段階2：世代を作る

`code/ch49/src/save_slot.cpp`（抜粋）：

```cpp
Result<std::uint32_t> SaveSlot::save(std::span<const SaveItem> items) {
    const std::vector<std::uint32_t> old = generations();
    const std::uint32_t added = old.empty() ? 1 : old.front() + 1;
    Transaction transaction = fs_.begin();
    for (const SaveItem& item : items) {
        HAKO_TRY(transaction.write_file(path_of(added, item.name), item.contents));
    }
    for (std::size_t i = keep_ - 1; i < old.size(); ++i) { // 新しいものを含めてkeep個を残す
        HAKO_TRY(transaction.remove_all(path_of(old[i], "")));
    }
    HAKO_TRY(transaction.commit());
    return added;
}
```

`remove_all`は、ディレクトリを中身ごと消します。第44章の演習で考えた操作です。

### 段階3：壊れていない世代を探す

`code/ch49/src/save_slot.cpp`（抜粋）：

```cpp
Result<std::uint32_t> SaveSlot::newest_healthy() {
    for (const std::uint32_t generation : generations()) {
        const Status status = fs_.verify(path_of(generation, ""));
        if (status) {
            return generation;
        }
        if (status.error() != Error::corrupt) {
            return fail(status.error());
        }
    }
    return fail(Error::not_found);
}
```

確かめるのは、読み込む前の1回だけです。その後は、ふつうに`Vfs`から読みます。

ゲームからは、次のように使います。

```text
hako::SaveSlot slot(*save_fs, hako::VPath::parse("slot1").value());

// セーブ
const hako::SaveItem items[] = {{"player.dat", player_bytes}, {"world.dat", world_bytes}};
if (const auto saved = slot.save(items); !saved) {
    // no_spaceなら、前の世代がそのまま残っている。ioなら、開き直して確かめる
}

// ロード
if (const auto generation = slot.newest_healthy()) {
    const hako::VPath path = slot.path_of(*generation, "player.dat");
    // pathを、Vfsで開いて読む
}
```

### 段階4：古い版のセーブを読む

イメージの形式とは別に、**ゲームのデータの形式**も変わっていきます。更新で、主人公に体力という項目が増えたとします。前の版で書いたセーブには、その値がありません。

セーブのファイルにも、第14章のヘッダーの約束を使います。読むときに版を見て、最新の形に直します。

`code/ch49/examples/save_migration.cpp`（抜粋）：

```cpp
// ゲームの中では、いつも最新の形で扱う
hako::Result<PlayerV2> load_player(hako::BlockDevice& file) {
    auto latest = hako::read_header<PlayerV2>(file, 0, player_magic, 2);
    if (latest || latest.error() == hako::Error::bad_magic) {
        return latest;
    }
    const auto old = hako::read_header<PlayerV1>(file, 0, player_magic, 1);
    HAKO_TRY(old); // 知らない版なら、ここでbad_version
    return PlayerV2{.magic = player_magic,
                    .version = 2,
                    .level = old->level,
                    .gold = old->gold,
                    .health = 100 + 10 * old->level, // 版1になかった値を、決めて埋める
                    .reserved = 0,
                    .header_crc = 0};
}
```

```powershell
.\out\msvc\examples\Release\save-migration.exe
```

```text
level 5, gold 300, health 150
```

ゲームのほかの部分は、版の違いを知りません。古い形を扱うコードは、この関数の中だけにあります。

パッチを取り消して（第30章）、古い版に戻すこともあります。そのとき、新しい版のセーブは、`bad_version`で読めません。上書きせずに、「新しい版で作られたセーブです」と伝えてください。

## テスト

電源を落とす位置を全部試し、世代がいつも完全であることを確かめます。

`code/ch49/tests/save_slot_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save slot: a power loss never leaves half a generation") {
    const auto start = new_image();
    {
        const auto fs = SaveFs::mount(start).value();
        for (int level = 1; level <= 3; ++level) {
            CHECK(save(*fs, level).has_value());
        }
    }
    const std::vector<std::byte> image(start->bytes().begin(), start->bytes().end());
    const auto before = contents_of(image).value();
    for (std::uint64_t position = 1;; ++position) {
        const auto device = std::make_shared<hako::FaultInjectionDevice>(image);
        const auto fs = SaveFs::mount(device).value();
        device->crash_after(position);
        const bool finished = save(*fs, 4).has_value();
        for (std::uint64_t seed = 0; seed < 50; ++seed) {
            const auto after = std::make_shared<hako::MemoryDevice>(device->after_power_loss(seed));
            CHECK(hako::check_save(*after).value().problems.empty());
            const auto found = SaveFs::mount(after).value();
            SaveSlot slot(*found, path("slot1"));
            const std::uint32_t newest = slot.newest_healthy().value();
            if (newest == 4) {
                CHECK(slot.generations() == Generations({4, 3, 2}));
                CHECK_EQ(contents_of(found).value().size(), 6u);
            } else {
                CHECK(contents_of(found) == before);
            }
        }
        if (finished) {
            break;
        }
    }
}
```

最新の世代の1バイトを変え、前の世代へ戻ることも確かめます。

`code/ch49/tests/save_slot_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save slot: go back when the newest one is damaged") {
    const auto device = new_image();
    auto fs = SaveFs::mount(device).value();
    CHECK(save(*fs, 1).has_value());
    CHECK(save(*fs, 2).has_value());
    // 世代2の中身を1バイト変える
    const auto at = std::ranges::find(device->bytes(), std::byte{'c'}) - device->bytes().begin();
    const std::byte wrong{'x'};
    CHECK(device->write_at(static_cast<std::uint64_t>(at), {&wrong, 1}).has_value());
    CHECK_EQ(SaveSlot(*fs, path("slot1")).newest_healthy().value(), 1u);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save slot:"
```

```text
[ ok ] save check: a healthy image
[ ok ] save check: find each kind of damage
[ ok ] save check: a changed byte in a file
[ ok ] save check: no problems after any power loss
[ ok ] save check: random damage never confuses the checker
[ ok ] save fs: create files in directories
[ ok ] save fs: names that cannot be created
[ ok ] save fs: a directory grows beyond one block
[ ok ] save fs: when the image is full, nothing changes
[ ok ] save fs: replace, remove and rename
[ ok ] save fs: removing everything gives all the blocks back
[ ok ] save fs: an open file keeps its old contents
[ ok ] save fs: read while another thread writes
[ ok ] save slot: keep the newest three generations
[ ok ] save slot: go back when the newest one is damaged
[ ok ] save slot: a power loss never leaves half a generation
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
[ ok ] save volume: a change too large for the journal is refused as a whole
[ ok ] save volume: formatting again forgets the old journal
28 run, 0 failed
```

## まとめて確定する効果

10個の3,000バイトのファイルを置き換えました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe save-cost --rounds 15
```

| 10 files | writes | flushes | median us | p99 us |
|---|---:|---:|---:|---:|
| one by one | 40.0 | 20.0 | 347 | 396 |
| one transaction | 13.0 | 2.0 | 243 | 319 |

この環境のWindowsでの、300回の結果です。`flush`は20回から2回に減りました。管理情報のブロックも、1回だけ書けば済みます。`flush`がドライブに届くまで待つ保存先では、この差がそのまま時間の差になります。第51章で測ります。

**費用も1つ増えました。** 中身のCRCを計算するようになったので、1 MiBのファイルの置き換えは、第46章の184マイクロ秒から、1,654マイクロ秒になりました。CRC32Cを1バイトずつ計算しているためです（第14章）。100バイトなら、差は見えません。大きなセーブデータを扱うなら、第14章の演習で作った、速い計算に置き換えてください。結果の値は同じなので、形式は変わりません。

## 形式を固定する

セーブ用イメージの形式は、この章でversion 1として固定します。遊んだ人の手元に、この形式のデータが残るからです。以後の章では変えません。

`save-format-demo`は、20ブロックの小さなイメージに`slot1/player.dat`を書き、0でない行だけを表示します。

```powershell
.\out\msvc\examples\Release\save-format-demo.exe
```

```text
block 0
00000000  48 41 4b 4f 53 41 56 00 01 00 00 00 00 10 00 00  HAKOSAV.........
00000010  14 00 00 00 0c 00 00 00 0a 00 00 00 01 00 00 00  ................
00000020  0b 00 00 00 01 00 00 00 02 00 00 00 08 00 00 00  ................
00000030  00 00 00 00 00 00 00 00 00 00 00 00 ee df 83 17  ................
block 1
00001000  48 41 4b 4f 53 41 56 00 01 00 00 00 00 10 00 00  HAKOSAV.........
00001010  14 00 00 00 0c 00 00 00 0a 00 00 00 01 00 00 00  ................
00001020  0b 00 00 00 01 00 00 00 02 00 00 00 08 00 00 00  ................
00001030  00 00 00 00 00 00 00 00 00 00 00 00 ee df 83 17  ................
block 2
00002000  48 41 4b 4f 4a 4e 4c 00 01 00 00 00 00 00 00 00  HAKOJNL.........
00002010  04 00 00 00 de 92 ef 73 00 00 00 00 00 00 00 00  .......s........
00002020  0a 00 00 00 0b 00 00 00 0c 00 00 00 0e 00 00 00  ................
block 3
00003000  ff 7f 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
block 4
00004000  02 00 00 00 01 00 00 00 00 10 00 00 00 00 00 00  ................
00004010  0c 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
00004080  02 00 00 00 01 00 00 00 00 10 00 00 00 00 00 00  ................
00004090  0e 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
00004100  01 00 00 00 01 00 00 00 07 00 00 00 00 00 00 00  ................
00004110  0d 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
00004170  00 00 00 00 00 00 00 00 00 00 00 00 78 97 45 d2  ............x.E.
block 5
00005000  01 00 00 00 05 00 00 00 73 6c 6f 74 31 00 00 00  ........slot1...
block 6
00006000  02 00 00 00 0a 00 00 00 70 6c 61 79 65 72 2e 64  ........player.d
00006010  61 74 00 00 00 00 00 00 00 00 00 00 00 00 00 00  at..............
block 10
0000a000  ff 7f 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
block 11
0000b000  02 00 00 00 01 00 00 00 00 10 00 00 00 00 00 00  ................
0000b010  0c 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
0000b080  02 00 00 00 01 00 00 00 00 10 00 00 00 00 00 00  ................
0000b090  0e 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
0000b100  01 00 00 00 01 00 00 00 07 00 00 00 00 00 00 00  ................
0000b110  0d 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00  ................
0000b170  00 00 00 00 00 00 00 00 00 00 00 00 78 97 45 d2  ............x.E.
block 12
0000c000  01 00 00 00 05 00 00 00 73 6c 6f 74 31 00 00 00  ........slot1...
block 13
0000d000  6c 65 76 65 6c 20 35 00 00 00 00 00 00 00 00 00  level 5.........
block 14
0000e000  02 00 00 00 0a 00 00 00 70 6c 61 79 65 72 2e 64  ........player.d
0000e010  61 74 00 00 00 00 00 00 00 00 00 00 00 00 00 00  at..............
```

それぞれの値の意味は、付録Aの仕様書にまとめました。

## 設計を振り返る

**世代の数だけ、場所を使います。** 3世代を残し、4つ目を書いてから古いものを消すので、最大で4世代分です。さらに、消したブロックは次の確定まで使えません。イメージの大きさは、1世代の5倍を目安にしてください。

**1回のトランザクションには、上限があります。** 変わる管理ブロックが、ジャーナルに入る数を超えると、`no_space`になります。既定では63個です。何百ものファイルを1回で書くなら、`journal_blocks`を増やしてください。

**CRCが合っても、内容が正しいとは限りません。** ゲームが間違った値を書けば、そのCRCも正しく計算されます。前の世代を、遊ぶ人が自分で選べる画面を用意しておくと、こうした場合にも助けになります。

**番号は、増え続けます。** 1分に1回セーブしても、32ビットの番号を使い切るには、8,000年以上かかります。

**クラウドとの同期は、別の問題です。** 2台で別々に遊んだ後、どちらを残すかは、ファイルシステムには決められません。世代の番号だけでは、どちらが先に進んでいるかも分かりません。

## 演習

1. **確認**：`keep`が3で、世代7、6、5が残っています。セーブを2回成功させた後、世代8の中身が壊れました。`newest_healthy`は、何を返しますか。
2. **改造**：自動セーブと、手動のセーブを、別々に数えて残すようにしてください。手動のセーブは、自動セーブに押し出されないようにします。
3. **設計**：セーブに時間がかかるようになり、別のスレッドで行うことにしました。ゲームは、その間も世界を変え続けます。何を、いつコピーしますか。

解答例は[付録E](appendix-e.md)にあります。
