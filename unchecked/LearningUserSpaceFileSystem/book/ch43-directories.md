# 第43章　ディレクトリ

## この章で作るもの

ファイルに名前を付けます。`slot1/player.dat`のようなパスから、前章のinodeを引けるようにします。

- 名前とinodeの番号の組を並べた、ディレクトリ
- `SaveFs`：セーブ用イメージを、`Vfs`から読めるようにするクラス
- 新しいファイルを作る`write_file`

## 問題：番号では、ゲームから使えない

前章のファイルは、0番、1番と呼ぶものでした。どの番号に主人公のデータが入っているのかを、ゲームが別に覚えておく必要があります。

しかも、番号は再利用されます。消したファイルの番号に、別のファイルが入るかもしれません。

第16章のアーカイブでは、全部のパスのハッシュを、作るときにまとめて並べました。セーブ用のイメージでは、1個のファイルを足すたびに表を作り直すことは避けたいところです。

## 考え方

### ディレクトリも、中身を持つファイル

ディレクトリを、「名前と番号の組が並んだファイル」として扱います。inodeの`kind`を2にして、普通のファイルと区別します。中身は、次の128バイトの項目を並べたものです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u32 | inode | 指しているinodeの番号。0なら、空いている項目 |
| 4 | u16 | name_length | 名前のバイト数 |
| 6 | u16 | reserved | 0 |
| 8 | char[120] | name | 名前。残りは0 |

inodeの0番は、根のディレクトリと決めます。根が、ほかのディレクトリの中に現れることはないので、「0なら空き」と書いても紛れません。

項目の大きさをそろえたので、1ブロックに32個入ります。消したら0に戻し、次に作るときに使い回します。代わりに、名前は1つ120バイトまでです。日本語なら、40文字まで入ります。

### 根からたどる

```mermaid
flowchart LR
    root["inode 0（根）"] -->|"項目 slot1 → 2"| slot["inode 2（ディレクトリ）"]
    slot -->|"項目 player.dat → 3"| player["inode 3（ファイル）"]
    root -->|"項目 settings.txt → 1"| settings["inode 1（ファイル）"]
```

`slot1/player.dat`を探すときは、根の中から`slot1`を探し、その中から`player.dat`を探します。

### 読むときは、一覧を使う

ゲームが読むたびに、根からたどるのは無駄です。`FileSystem`の約束では、`PathId`（パスのハッシュ）だけで探せなければならない、という事情もあります。

マウントするときに全部をたどり、パスからファイルを引く一覧をメモリに作ります。書き込みのたびに、一覧も作り直します。数百個のファイルなら、わずかな時間です。

## 実装

`code/ch43`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_format.hpp` | `DirEntry`と、ディレクトリの`kind` |
| `src/save_volume.cpp` | 根を作る。ディレクトリを大きくする`grow` |
| `include/hako/save_fs.hpp`、`src/save_fs.cpp` | `SaveFs` |
| `include/hako/concurrent_device.hpp` | `make_exclusive` |
| `tests/save_fs_test.cpp` | テスト |

### 段階1：項目を探す

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::for_each_slot(std::uint32_t dir, FunctionRef<bool(const Slot&)> visit) {
    const auto inode = volume_.inode(dir);
    HAKO_TRY(inode);
    const auto extents = volume_.extents(*inode);
    HAKO_TRY(extents);
    for (const Extent& extent : *extents) {
        for (std::uint32_t block = extent.start; block < extent.start + extent.count; ++block) {
            for (std::uint32_t index = 0; index < entries_per_block; ++index) {
                const auto bytes = volume_.view(block);
                HAKO_TRY(bytes);
                Slot slot{block, index, {}};
                std::memcpy(&slot.entry, bytes->data() + index * sizeof(DirEntry),
                            sizeof(DirEntry));
                if (!visit(slot)) {
                    return {};
                }
            }
        }
    }
    return {};
}
```

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Result<SaveFs::Slot> SaveFs::find_slot(std::uint32_t dir, std::string_view name) {
    Slot found{};
    HAKO_TRY(for_each_slot(dir, [&](const Slot& slot) {
        if (slot.entry.inode != 0 && slot.name() == name) {
            found = slot;
        }
        return found.entry.inode == 0;
    }));
    return found;
}
```

`Slot`は、項目の内容と、置いてある場所の組です。場所を覚えておくと、後で書き換えるときに、もう一度探さずに済みます。

### 段階2：項目を足す

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::add_entry(std::uint32_t dir, std::string_view name, std::uint32_t inode) {
    Slot added{};
    if (name.size() > added.entry.name.size()) {
        return fail(Error::invalid_argument);
    }
    HAKO_TRY(for_each_slot(dir, [&](const Slot& slot) { // 空いている項目を探す
        if (slot.entry.inode == 0) {
            added = slot;
        }
        return slot.entry.inode != 0;
    }));
    if (added.block == 0) { // なければ、ディレクトリを1ブロック大きくする
        const auto block = volume_.grow(dir);
        HAKO_TRY(block);
        added.block = *block;
    }
    added.entry = {.inode = inode, .name_length = static_cast<std::uint16_t>(name.size())};
    std::ranges::copy(name, added.entry.name.begin());
    return put_slot(added);
}
```

空いている項目があれば使い、なければ`grow`でディレクトリを1ブロック大きくします。

### 段階3：ファイルを作る

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Result<std::uint32_t> SaveFs::make_directory(std::string_view path) {
    if (path.empty()) {
        return root_inode;
    }
    const auto [parent_path, name] = split_last(path);
    const auto parent = make_directory(parent_path);
    HAKO_TRY(parent);
    const auto slot = find_slot(*parent, name);
    HAKO_TRY(slot);
    if (slot->entry.inode != 0) {
        const auto inode = volume_.inode(slot->entry.inode);
        HAKO_TRY(inode);
        if (inode->kind != InodeKind::directory) {
            return fail(Error::already_exists); // 途中の名前が、ファイルになっている
        }
        return slot->entry.inode;
    }
    const auto number = volume_.unused_inode();
    HAKO_TRY(number);
    HAKO_TRY(volume_.set_inode(*number, {.kind = InodeKind::directory}));
    HAKO_TRY(add_entry(*parent, name, *number));
    return number;
}
```

`a/b/c`を作るには、先に`a/b`が必要です。自分自身を呼び出して、親から順に用意します。本書のほかのファイルシステムと同じく、ディレクトリはファイルのために自動で作られるものとし、空のディレクトリだけを作る関数は用意しません。

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::create_file(std::string_view path, ByteSpan contents) {
    const auto [parent_path, name] = split_last(path);
    const auto parent = make_directory(parent_path);
    HAKO_TRY(parent);
    const auto slot = find_slot(*parent, name);
    HAKO_TRY(slot);
    if (slot->entry.inode != 0) {
        return fail(Error::already_exists);
    }
    const auto inode = volume_.write_contents(contents);
    HAKO_TRY(inode);
    const auto number = volume_.unused_inode();
    HAKO_TRY(number);
    HAKO_TRY(volume_.set_inode(*number, *inode));
    return add_entry(*parent, name, *number);
}
```

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::write_file(const VPath& path, ByteSpan contents) {
    if (path.view().empty()) {
        return fail(Error::invalid_argument); // 根はディレクトリ
    }
    if (const Status status = create_file(path.view(), contents); !status) {
        volume_.discard();
        return status;
    }
    HAKO_TRY(volume_.write_back());
    return load_files();
}
```

途中で場所が足りなくなっても、`discard`で全部をなかったことにできます。第41章で、変更をためるようにした効果が、ここで出ました。

### 段階4：一覧を作る

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Status SaveFs::load_files() {
    Files files;
    std::map<PathId, std::shared_ptr<const File>> ids;
    struct Dir {
        std::uint32_t inode;
        std::string prefix;
    };
    std::vector<Dir> dirs{{root_inode, ""}};
    std::vector<bool> seen(volume_.inode_count());
    seen[root_inode] = true;
    while (!dirs.empty()) {
        const Dir dir = std::move(dirs.back());
        dirs.pop_back();
        Status status;
        // 途中で止まった書き込みが残した、おかしな記録に気づけるのは、ここだけ
        const auto add = [&](const Slot& slot) -> Status {
            const std::uint32_t number = slot.entry.inode;
            if (slot.entry.name_length > slot.entry.name.size() || number >= seen.size() ||
                seen[number]) {
                return fail(Error::corrupt);
            }
            seen[number] = true;
            std::string path = dir.prefix + std::string(slot.name());
            const auto inode = volume_.inode(number);
            HAKO_TRY(inode);
            if (inode->kind == InodeKind::directory) {
                dirs.push_back({number, std::move(path) + '/'});
                return {};
            }
            auto extents = volume_.extents(*inode);
            HAKO_TRY(extents);
            if (inode->kind != InodeKind::file) {
                return fail(Error::corrupt);
            }
            const auto file = std::make_shared<const File>(File{inode->size, std::move(*extents)});
            if (!ids.emplace(path_id(path), file).second) {
                return fail(Error::corrupt); // 同じ名前が2つある
            }
            files.emplace(std::move(path), file);
            return {};
        };
        HAKO_TRY(for_each_slot(dir.inode, [&](const Slot& slot) {
            if (slot.entry.inode != 0) {
                status = add(slot);
            }
            return status.has_value();
        }));
        HAKO_TRY(status);
    }
    const std::scoped_lock lock(mutex_);
    files_ = std::move(files);
    ids_ = std::move(ids);
    return {};
}
```

同じinodeが2か所から指されていないか、名前の長さや番号が範囲に収まっているかを、ここで調べます。前章と同じ理由で、マウントしたときと書き込んだ後にだけ行い、ファイルを読むたびには行いません。

`seen`がないと、壊れたイメージでディレクトリが輪になっていたとき、永久に終わりません。

### 段階5：Vfsから読む

`stat`、`open`、`close`、`list`は、一覧を見るだけです。`read`は、開いたときに決まった場所から読みます。

`code/ch43/src/save_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> SaveFs::read(Node node, std::uint64_t offset, MutableByteSpan dst, Scratch&) {
    std::shared_ptr<const File> file;
    {
        const std::scoped_lock lock(mutex_);
        if (const auto* found = open_.get(node)) {
            file = *found;
        }
    }
    if (!file) {
        return fail(Error::stale_handle);
    }
    const std::uint64_t rest = file->size - std::min(offset, file->size);
    dst = dst.first(static_cast<std::size_t>(std::min<std::uint64_t>(dst.size(), rest)));
    HAKO_TRY(volume_.read(file->extents, offset, dst));
    return dst.size();
}
```

`Streamer`のI/Oスレッドが読んでいる間に、ゲームのスレッドが別のファイルを書くことがあります。第34章の`make_concurrent`は、「同時に読む」ことしか約束しません。そこで、書き込みも含めて1つずつ順番に実行する`make_exclusive`を加え、マウントするときに保存先を包みます。

### 段階6：バイト列を見る

```powershell
.\out\msvc\examples\Release\save-demo.exe
```

```text
inode 0: directory, block 20
00000000  01 00 00 00 0c 00 00 00 73 65 74 74 69 6e 67 73  ........settings
00000010  2e 74 78 74 00 00 00 00 00 00 00 00 00 00 00 00  .txt............
00000000  02 00 00 00 05 00 00 00 73 6c 6f 74 31 00 00 00  ........slot1...
00000010  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
inode 2: directory, block 22
00000000  03 00 00 00 0a 00 00 00 70 6c 61 79 65 72 2e 64  ........player.d
00000010  61 74 00 00 00 00 00 00 00 00 00 00 00 00 00 00  at..............
00000000  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
00000010  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
```

根の2つの項目が、`settings.txt`（inode 1）と`slot1`（inode 2）を指しています。`slot1`はディレクトリで、中に`player.dat`（inode 3）があります。

## テスト

`code/ch43/tests/save_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save fs: create files in directories") {
    const auto device = new_image();
    {
        const auto fs = SaveFs::mount(device).value();
        CHECK_EQ(names_in(*fs, ""), "");
        CHECK(fs->write_file(path("settings.txt"), bytes("volume=7")).has_value());
        CHECK(fs->write_file(path("slot1/player.dat"), bytes("level 5")).has_value());
        CHECK(fs->write_file(path("slot1/world/forest.dat"), bytes("rain")).has_value());
        CHECK_EQ(text_of(fs, "slot1/player.dat"), "level 5");
    }
    const auto fs = SaveFs::mount(device).value(); // もう一度開いても、残っている
    CHECK_EQ(names_in(*fs, ""), "settings.txt slot1/ ");
    CHECK_EQ(names_in(*fs, "slot1"), "player.dat world/ ");
    CHECK_EQ(text_of(fs, "settings.txt"), "volume=7");
    CHECK_EQ(text_of(fs, "slot1/world/forest.dat"), "rain");
    CHECK_EQ(text_of(fs, "slot1/world"), "not found");
}
```

場所が足りないときに、何も変わらないことも確かめます。

`code/ch43/tests/save_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save fs: when the image is full, nothing changes") {
    const auto device = new_image({.block_count = 12, .inode_count = 32}); // 使えるのは8ブロック
    const auto fs = SaveFs::mount(device).value();
    CHECK(fs->write_file(path("a"), std::vector<std::byte>(3 * 4096)).has_value());
    CHECK(fs->write_file(path("d/b"), std::vector<std::byte>(4 * 4096)).error() == Error::no_space);
    CHECK_EQ(names_in(*fs, ""), "a ");
    CHECK(fs->write_file(path("b"), std::vector<std::byte>(4 * 4096)).has_value());
    CHECK_EQ(names_in(*SaveFs::mount(device).value(), ""), "a b ");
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
14 run, 0 failed
```

## 設計を振り返る

**1つのディレクトリに何万個も入れると、遅くなります。** 名前を探すたびに、項目を前から全部見るからです。汎用のファイルシステムは、名前のハッシュで分けたり、木にしたりして、この問題に対処しています。セーブデータでは、必要になりません。

**名前を固定の長さにしました。** 短い名前では、ほとんどが0で埋まる無駄が出ます。長さに合わせて詰めれば多く入りますが、消した跡に、長い名前が入らないことがあります。項目を動かす処理も要ります。

**パスの一覧だけを持つ方法もあります。** ディレクトリを作らず、パス全体とinodeの組を1つの表に並べる方法です。この章より単純になります。それでもディレクトリに分けたのは、次章の名前の変更のためです。`slot1`を`slot2`に変えるとき、書き換える項目は1つで済み、中のファイルには触りません。

## 演習

1. **確認**：1つのディレクトリに100個のファイルがあります。ディレクトリの中身は何ブロックですか。そのうち、空いている項目はいくつですか。
2. **改造**：名前を探すとき、文字列を比べる前に、名前の長さを比べるようにしてください。さらに速くするために、`reserved`に何を入れられますか。
3. **設計**：大文字と小文字だけが違う名前は、第5章でアーカイブに同居できないと決めました。`SaveFs`でも禁止するには、どこで調べますか。

解答例は[付録E](appendix-e.md)にあります。
