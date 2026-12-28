# 第44章　置き換え、削除、名前の変更

## この章で作るもの

`SaveFs`に、残りの操作を加えます。

- `write_file`：すでにあるファイルを、新しい内容で置き換える
- `remove`：ファイルを消す
- `rename`：ファイルやディレクトリの名前を変える

この章の終わりで、ふだん使う分には、ひととおり動くようになります。ただし、**電源が落ちたときのことは、まだ考えていません。** 次の章で、わざと壊します。

## 問題：同じ場所に上書きすると、読んでいる人が困る

ファイルを置き換える最も素直な方法は、前と同じブロックに、新しい中身を書くことです。

ところが、そのファイルを、別のスレッドが読んでいる途中かもしれません。前半は古い内容、後半は新しい内容という、どちらでもないデータが読めてしまいます。

書いている途中でゲームが終わった場合は、もっと困ります。前の内容はもう上書きされていて、戻せません。

## 考え方

### 使っている場所には書かない

置き換えるときも、いつも空いているブロックに書きます。

```mermaid
flowchart LR
    subgraph 前
        i1["inode"] --> a["ブロック 30〜33"]
    end
    subgraph 後
        i2["inode"] --> b["ブロック 50〜53（新しい中身）"]
        c["ブロック 30〜33（空きに戻す）"]
    end
    前 --> 後
```

1. 新しい中身を、空いているブロックに書く
2. inodeが指す場所を、新しいほうに変える
3. 古いブロックを空きに戻す

中身を書いている間は、古いファイルがそのまま残っています。切り替わるのは、inodeを書き換えたときです。

代わりに、置き換えるファイルと同じ大きさの空きが必要です。イメージを、ファイルの合計の2倍以上にしておくのは、このためでもあります。

### 開いているファイルを守る

古いブロックを空きに戻すと、次の書き込みで使われるかもしれません。古いファイルを開いたままの人がいたら、中身が別のファイルに変わってしまいます。

第7章の`MemoryFs`は、置き換える前の内容が見え続けることを約束しました。`SaveFs`でも同じ約束を守ります。開かれている間は、空きになったブロックでも、割り当てに使いません。

## 実装

`code/ch44`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_fs.hpp`、`src/save_fs.cpp` | 3つの操作と、開いているファイルの保護 |
| `include/hako/save_volume.hpp` | 割り当てに使わないブロックを決める`set_avoided` |
| `tests/save_fs_test.cpp`、`bench/save_cost.*` | テストと測定 |

### 段階1：手順と、書き込みを分ける

どの操作も、「変更をためる手順」と「保存先に書く処理」に分かれます。後のほうは共通です。

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::finish(Status steps) {
    if (!steps) {
        volume_.discard();
        return steps;
    }
    HAKO_TRY(volume_.write_back());
    return load_files();
}
```

手順のどこかで失敗したら、ためた変更を捨てます。手順の側では、途中で失敗したときの後始末を考えなくて済みます。

### 段階2：置き換える

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::write_steps(std::string_view path, ByteSpan contents) {
    if (path.empty()) {
        return fail(Error::invalid_argument); // 根はディレクトリ
    }
    const auto [parent_path, name] = split_last(path);
    const auto parent = make_directory(parent_path);
    HAKO_TRY(parent);
    const auto slot = find_slot(*parent, name);
    HAKO_TRY(slot);
    // 先に新しい場所へ書く。古い中身には、まだ触らない
    const auto inode = volume_.write_contents(contents);
    HAKO_TRY(inode);
    if (slot->entry.inode == 0) {
        const auto number = volume_.unused_inode();
        HAKO_TRY(number);
        HAKO_TRY(volume_.set_inode(*number, *inode));
        return add_entry(*parent, name, *number);
    }
    const auto old = volume_.inode(slot->entry.inode);
    HAKO_TRY(old);
    if (old->kind != InodeKind::file) {
        return fail(Error::already_exists);
    }
    HAKO_TRY(volume_.release_contents(*old));
    return volume_.set_inode(slot->entry.inode, *inode);
}
```

inodeの番号は変わりません。ディレクトリの項目に触らず、inodeの1か所を書き換えるだけで済みます。

### 段階3：消す

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::remove_steps(std::string_view path) {
    if (path.empty()) {
        return fail(Error::invalid_argument);
    }
    auto slot = find(path);
    HAKO_TRY(slot);
    const auto inode = volume_.inode(slot->entry.inode);
    HAKO_TRY(inode);
    if (inode->kind != InodeKind::file) {
        return fail(Error::not_found); // その名前のファイルはない
    }
    HAKO_TRY(drop_file(*slot));
    slot->entry = {};
    HAKO_TRY(put_slot(*slot));
    return remove_empty(split_last(path).first);
}
```

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::remove_empty(std::string_view dir) {
    while (!dir.empty()) {
        auto slot = find(dir);
        HAKO_TRY(slot);
        bool empty = true;
        HAKO_TRY(for_each_slot(slot->entry.inode, [&](const Slot& child) {
            empty = child.entry.inode == 0;
            return empty;
        }));
        if (!empty) {
            return {};
        }
        HAKO_TRY(drop_file(*slot));
        slot->entry = {};
        HAKO_TRY(put_slot(*slot));
        dir = split_last(dir).first;
    }
    return {};
}
```

最後のファイルが消えたら、ディレクトリも消します。ファイルがあるときだけディレクトリがある、という決まりを保つためです。

### 段階4：名前を変える

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::rename_steps(std::string_view from, std::string_view to) {
    if (from.empty() || to.empty() || to.starts_with(std::string(from) + '/')) {
        return fail(Error::invalid_argument); // 自分の中へは移せない
    }
    auto source = find(from);
    HAKO_TRY(source);
    if (from == to) {
        return {};
    }
    const auto [parent_path, name] = split_last(to);
    const auto parent = make_directory(parent_path);
    HAKO_TRY(parent);
    auto target = find_slot(*parent, name);
    HAKO_TRY(target);
    if (target->entry.inode == 0) {
        HAKO_TRY(add_entry(*parent, name, source->entry.inode));
    } else {
        const auto moved = volume_.inode(source->entry.inode);
        HAKO_TRY(moved);
        const auto replaced = volume_.inode(target->entry.inode);
        HAKO_TRY(replaced);
        if (moved->kind != InodeKind::file || replaced->kind != InodeKind::file) {
            return fail(Error::already_exists);
        }
        HAKO_TRY(drop_file(*target));
        target->entry.inode = source->entry.inode;
        HAKO_TRY(put_slot(*target));
    }
    source->entry = {};
    HAKO_TRY(put_slot(*source));
    return remove_empty(split_last(from).first);
}
```

中身は、ファイルでもディレクトリでも動かしません。項目を1つ足し、1つ消すだけです。

`a`を`a/b`に変えることは禁止します。許すと、自分の中に自分がある、根からたどれない輪ができます。

### 段階5：開いているファイルを守る

`code/ch44/src/save_fs.cpp`（抜粋）：

```cpp
void SaveFs::avoid_open_files() {
    std::set<std::uint32_t> blocks;
    const std::scoped_lock lock(mutex_);
    std::erase_if(older_, [](const auto& file) { return file.expired(); });
    for (const auto& older : older_) {
        if (const auto file = older.lock()) {
            for (const Extent& extent : file->extents) {
                for (std::uint32_t i = 0; i < extent.count; ++i) {
                    blocks.insert(extent.start + i);
                }
            }
        }
    }
    volume_.set_avoided(std::move(blocks));
}
```

一覧は書き込みのたびに作り直すので、前の一覧にあったファイルを、`std::weak_ptr`で覚えておきます。閉じられていれば自動的に無効になります。まだ開かれていれば、そのブロックを避けます。

## テスト

`code/ch44/tests/save_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save fs: replace, remove and rename") {
    const auto device = new_image();
    auto fs = SaveFs::mount(device).value();
    CHECK(fs->write_file(path("slot1/player.dat"), bytes("level 5")).has_value());
    CHECK(fs->write_file(path("slot1/player.dat"), bytes("level 6!")).has_value());
    CHECK_EQ(text_of(fs, "slot1/player.dat"), "level 6!");
    CHECK(fs->write_file(path("tmp"), bytes("level 7")).has_value());
    CHECK(fs->rename(path("tmp"), path("slot1/player.dat")).has_value()); // 置き換える
    CHECK(fs->rename(path("slot1"), path("old/slot1")).has_value());      // ディレクトリごと移す
    fs = SaveFs::mount(device).value();
    CHECK_EQ(names_in(*fs, ""), "old/ ");
    CHECK_EQ(text_of(fs, "old/slot1/player.dat"), "level 7");

    CHECK(fs->rename(path("old"), path("old/deeper")).error() == Error::invalid_argument);
    CHECK(fs->rename(path("nothing"), path("x")).error() == Error::not_found);
    CHECK(fs->remove(path("old/slot1")).error() == Error::not_found);
    CHECK(fs->remove(path("old/slot1/player.dat")).has_value());
    CHECK_EQ(names_in(*fs, ""), ""); // 空になったディレクトリは残らない
}
```

割り当てと解放の数が合っていることは、全部を消して、空きが元に戻るかどうかで確かめます。

`code/ch44/tests/save_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save fs: removing everything gives all the blocks back") {
    const auto device = new_image();
    const auto empty = hako::SaveVolume::mount(device).value().free_blocks().value();
    const auto fs = SaveFs::mount(device).value();
    for (int round = 0; round < 3; ++round) {
        for (int i = 0; i < 50; ++i) {
            CHECK(fs->write_file(path(std::format("d/{}", i)),
                                 std::vector<std::byte>(5000u * static_cast<unsigned>(i)))
                      .has_value());
        }
        for (int i = 0; i < 50; ++i) {
            CHECK(fs->remove(path(std::format("d/{}", i))).has_value());
        }
    }
    // 根のディレクトリに使った1ブロックだけが残る
    CHECK_EQ(hako::SaveVolume::mount(device).value().free_blocks().value(), empty - 1);
}
```

小さなイメージで何度も置き換え、開いているファイルの中身が変わらないことも確かめます。

`code/ch44/tests/save_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save fs: an open file keeps its old contents") {
    const auto fs = SaveFs::mount(new_image({.block_count = 20, .inode_count = 32})).value();
    CHECK(fs->write_file(path("a"), bytes("old")).has_value());
    hako::Vfs vfs(fs);
    const auto file = vfs.open("a").value();
    for (int i = 0; i < 40; ++i) { // 空きを何周も使い回す
        CHECK(fs->write_file(path("a"), bytes(std::format("new {}", i))).has_value());
    }
    std::string text(3, ' ');
    CHECK_EQ(vfs.read(file, 0, std::as_writable_bytes(std::span(text))).value(), 3u);
    CHECK_EQ(text, "old");
    CHECK_EQ(text_of(fs, "a"), "new 39");
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save fs:"
```

```text
[ ok ] save fs: create files in directories
[ ok ] save fs: names that cannot be created
[ ok ] save fs: a directory grows beyond one block
[ ok ] save fs: when the image is full, nothing changes
[ ok ] save fs: replace, remove and rename
[ ok ] save fs: removing everything gives all the blocks back
[ ok ] save fs: an open file keeps its old contents
[ ok ] save fs: read while another thread writes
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
18 run, 0 failed
```

## 費用を測る

1個のファイルを置き換えたときの、保存先への要求を数えます。第46章で、安全にした後の値と比べます。

```powershell
.\out\msvc\bench\Release\hako-bench.exe save-cost --rounds 15
```

| file size | writes | written KiB | flushes | median us | p99 us |
|---:|---:|---:|---:|---:|---:|
| 100 | 3.0 | 8.1 | 1.0 | 22 | 25 |
| 65536 | 3.0 | 72.0 | 1.0 | 24 | 35 |
| 1048576 | 3.0 | 1032.0 | 1.0 | 153 | 344 |

この環境のWindowsでの、300回の結果です。保存先は`StdFileDevice`なので、`flush`は、データをOSに渡すところまでしか待ちません。

書き込みは3回です。中身と、ビットマップと、inode表に1回ずつです。名前は変わらないので、ディレクトリには書きません。中身は続いたブロックに入るので、1 MiBでも1回の要求で済みます。100バイトと64 KiBの時間は、ほとんど同じです。小さなセーブでは、量ではなく、要求の回数が時間を決めています。

## 設計を振り返る

**この実装は、まだ安全ではありません。** `write_back`は、ビットマップ、inode表、ディレクトリの各ブロックを、1つずつ順に書きます。その途中で電源が落ちたら、どうなるでしょうか。中身を新しい場所に書いても、それだけでは足りません。次の章で、実際に何が起こるかを調べます。

**小さな変更でも、4 KiB単位で書きます。** 100バイトのファイルを置き換えるために、管理情報のブロックも書きます。セーブの回数は多くないので、本書では減らす工夫をしません。

**一覧を、毎回全部作り直しています。** 変わったところだけを直せば速くなりますが、間違えると、メモリの一覧と保存先の内容が食い違います。数百個のファイルなら、作り直すほうが安心です。

**権限や更新日時は、持ちません。** ゲームのセーブデータでは、必要ならファイルの中身に書けます。

## 演習

1. **確認**：空きが10ブロックのイメージに、8ブロックのファイルがあります。同じ大きさの内容で置き換えられますか。12ブロックの内容ならどうですか。空きの10ブロックに、そのファイルの8ブロックは含みません。
2. **改造**：ディレクトリを、中身ごと消す`remove_all`を作ってください。途中で失敗したら、何も消えていない状態に戻るようにします。
3. **設計**：`write_back`は、変えたブロックを番号の順に書いています。ビットマップ、inode表、ディレクトリの順です。この順番の途中で止まったら、どの時点で、どんな問題が起こりますか。別の順番なら安全になりますか。

解答例は[付録E](appendix-e.md)にあります。
