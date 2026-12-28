# 第30章　安全な切り替えと巻き戻し

## この章で作るもの

新しいアーカイブができた後、「これからはこちらを使う」と切り替える部分を作ります。

- どの瞬間に電源が落ちても、古い版か新しい版のどちらかで起動できる
- 問題があれば、1つ前の版にすぐ戻せる
- ゲームの実行中に切り替えても、開いているファイルは壊れない

この3つを、Windows、Linux、macOSのどれでも同じ手順で実現します。

## 問題：上書きも、置き換えも、当てにできない

できあがったアーカイブを、どうやって本番の場所に置くかを考えます。

**使用中のファイルに上書きする**のは、論外です。途中で止まれば、新旧が混ざったファイルが残ります。

**別の名前で作り、`std::filesystem::rename`で置き換える**方法は、よく使われます。Linuxでは、置き換えは一瞬で終わり、誰かが古いファイルを開いていても成功します。ところが、Windowsでは、開いているファイルがあると失敗することがあります。ゲームの実行中に、裏で更新することはできません。

ファイルを開くときに特別な指定をすれば避けられますが、ウイルス対策ソフトのように、自分以外のプログラムが開いている場合もあります。

## 考え方

### ファイルは置き換えず、記録を書き換える

アーカイブには、内容から決まる名前を付けます。`toc_hash`を16進数で書いた名前なら、版が違えば必ず違う名前になります。新しいアーカイブは、古いものの隣に作ります。

```text
game/
  current.bin                              どれを使うかの記録
  41a0…e2.hako                             1つ前の版
  93bc…07.hako                             今の版
```

使うものを決めるのは、`current.bin`の中の小さな記録です。切り替えは、この記録の書き換えだけで終わります。アーカイブのファイルは、一度作ったら変えません。

### 記録を2か所に置く

記録を書いている途中で止まったら、記録が壊れます。そこで、場所を2つ用意し、交互に書きます。

```mermaid
flowchart LR
    subgraph f["current.bin（8,192バイト）"]
        s0["位置0<br/>世代2：v2を使う"]
        s1["位置4096<br/>世代3：v3を使う"]
    end
    n["次に書く世代4"] -->|古いほうに上書き| s0
```

世代は、書くたびに1増える番号です。読むときは、両方を調べ、CRCが正しいもののうち、世代の大きいほうを使います。

- 世代4を書いている途中で止まったら、位置0のCRCが合わなくなる。位置4096の世代3が残っているので、v3で起動する
- 書き終えていれば、世代4で起動する

どちらの場合も、正しい状態が残ります。2つの場所を4,096バイト離したのは、保存装置が大きな単位で書き込むとき、片方の失敗がもう片方を巻き込みにくくするためです。

記録は64バイトです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | `magic` | `HAKOUSE`と0 |
| 8 | u32 | `version` | 1 |
| 12 | u32 | `reserved0` | 0 |
| 16 | u64 | `generation` | 世代 |
| 24 | u64×2 | `current` | 使うアーカイブの`toc_hash` |
| 40 | u64×2 | `previous` | 1つ前のアーカイブ。なければ0 |
| 56 | u32 | `reserved1` | 0 |
| 60 | u32 | `header_crc` | 先頭60バイトのCRC32C |

### 手順

1. すでに新しい版なら、何もしない
2. 空き容量を調べる
3. 新しいアーカイブを組み立て、`flush`する
4. 開いてみて、頼んだ版かどうかを確かめる
5. 記録を書き、`flush`する。**この瞬間に切り替わる**
6. 今の版と1つ前の版のほかは、消す

5より前に止まれば古い版、後に止まれば新しい版です。1つ前の版を残してあるので、戻すときも、記録を1回書くだけです。

## 実装

`code/ch30`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/install.hpp`、`src/install.cpp` | 記録と、インストール先の管理 |
| `tools/hako_patch.cpp` | `install`と`rollback` |
| `tests/install_test.cpp` | テスト |
| `tests/temp_dir.hpp` | 第8章のテストにあった、一時ディレクトリの処理を移した |

### 段階1：記録の読み書き

`code/ch30/src/install.cpp`（抜粋）：

```cpp
Result<InstallRecord> read_install_record(BlockDevice& device) {
    Result<InstallRecord> newest = fail(Error::bad_header);
    for (const std::uint64_t offset : {std::uint64_t{0}, install_slot_size}) {
        const auto record =
            read_header<InstallRecord>(device, offset, install_magic, install_version);
        if (record && (!newest || record->generation > newest->generation)) {
            newest = record;
        }
    }
    return newest;
}
```

`code/ch30/src/install.cpp`（抜粋）：

```cpp
Status write_install_record(BlockDevice& device, InstallRecord record) {
    record.magic = install_magic;
    record.version = install_version;
    seal_header(record);
    // 世代が奇数なら後ろ、偶数なら前。前の世代の記録は、必ずもう片方にある
    HAKO_TRY(write_object(device, record.generation % 2 * install_slot_size, record));
    return device.flush();
}
```

第14章の`read_header`と`seal_header`を、そのまま使えました。

世代が1ずつ増えることと、置く場所を世代の偶数・奇数で決めることから、上書きされるのは必ず古いほうになります。

### 段階2：更新

`code/ch30/src/install.cpp`（抜粋）：

```cpp
Status Installation::update(const Hash128& id, std::uint64_t size, BuildArchive build) {
    if (id == current()) {
        return {};
    }
    const fs::path path = path_of(id);
    std::error_code ec;
    const bool started = fs::exists(path, ec); // 前回の続き
    if (!started) {
        const fs::space_info space = fs::space(dir_, ec);
        if (!ec && space.available < size) {
            return fail(Error::no_space);
        }
    }
    {
        const auto out =
            StdFileDevice::open(path, started ? OpenMode::read_write : OpenMode::create);
        HAKO_TRY(out);
        HAKO_TRY(build(**out));
        HAKO_TRY((*out)->flush());
    }
    HAKO_TRY(open_archive(path, id)); // 頼んだとおりのものができたか
    HAKO_TRY(switch_to(id));
    remove_unused();
    return {};
}
```

`build`は、アーカイブの組み立て方を外から渡す関数です。前々章の`apply_update`でも、前章の`apply_binary_patch`でも、丸ごとの受信でも使えます。

同じ名前のファイルがすでにあれば、前回の続きか、1つ前の版として残してあったものです。どちらの場合も、`build`は正しい部分を確かめて飛ばすので、特別な扱いは要りません。

### 段階3：片づけ

`code/ch30/src/install.cpp`（抜粋）：

```cpp
void Installation::remove_unused() const {
    std::error_code ec;
    for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& path = it->path();
        if (path.extension() == ".hako" && path != path_of(current()) &&
            path != path_of(previous())) {
            std::error_code ignored; // Windowsでは、開いているファイルは消せない。次の更新で消す
            fs::remove(path, ignored);
        }
    }
}
```

片づけの失敗は無視します。ディスクが少し余計に使われるだけで、ゲームは正しく動くからです。実行中のゲームが古いアーカイブを開いていれば、Windowsでは消せません。次の更新のときに、もう一度試します。

### 段階4：実行中の差し替え

第17章で、動作中にアーカイブを差し替える話を先送りしました。必要な部品は、もうそろっています。

`code/ch30/tests/install_test.cpp`（抜粋）：

```cpp
        const std::shared_ptr<hako::FileSystem> next = installation.mount().value();
        CHECK(vfs.mount(root, next).has_value());
        CHECK(vfs.unmount(root, *used).has_value());
        used = next;
```

新しいものを先に重ねてから、古いものを外します。第9章で、開いたファイルに`shared_ptr`を持たせたので、開いているファイルは、閉じるまで古いアーカイブを読み続けます。

ただし、ゲームの側にも注意が要ります。古い地図の続きを読んでいるときに、新しい版の敵の表を読めば、食い違いが起きます。差し替えは、タイトル画面のような、何も開いていない場面で行うのが安全です。

### 段階5：ツール

```powershell
.\out\msvc\tools\Release\hako-patch.exe install game v2.manifest v2.hako
.\out\msvc\tools\Release\hako-patch.exe rollback game
```

## テスト

記録の64バイトが、途中のどこまで届いた状態でも、正しい版を選ぶことを確かめます。

`code/ch30/tests/install_test.cpp`（抜粋）：

```cpp
HAKO_TEST("install: a torn record leaves the older one") {
    MemoryDevice before{std::vector<std::byte>(hako::install_file_size)};
    CHECK(hako::read_install_record(before).error() == Error::bad_header);
    CHECK(hako::write_install_record(before, record_of(1, 111)).has_value());
    CHECK(hako::write_install_record(before, record_of(2, 222)).has_value());
    MemoryDevice after(before);
    CHECK(hako::write_install_record(after, record_of(3, 333)).has_value());

    // 記録の64バイトが、先頭からlengthバイトだけ届いた状態
    for (std::size_t length = 0; length <= sizeof(InstallRecord); ++length) {
        MemoryDevice torn(before);
        CHECK(torn.write_at(hako::install_slot_size,
                            after.bytes().subspan(hako::install_slot_size, length))
                  .has_value());
        const std::uint64_t current = hako::read_install_record(torn).value().current.low;
        CHECK_EQ(current, length == sizeof(InstallRecord) ? 333u : 222u);
    }
}
```

全部が届いて初めて、333に切り替わります。

アーカイブの組み立てを、すべての書き込みの位置で止めるテストでは、毎回`Installation`を開き直し、古い版の題名が読めることを確かめます。

`code/ch30/tests/install_test.cpp`（抜粋）：

```cpp
HAKO_TEST("install: a failed update leaves the current version") {
    const TempDir dir("install-stop");
    const Release v1("one");
    const Release v2("two");
    Installation first = Installation::open(dir.root).value();
    CHECK(v1.install(first).has_value());
    std::size_t stops = 0;
    for (bool stopped = true; stopped; ++stops) {
        Installation installation = Installation::open(dir.root).value();
        std::filesystem::remove(installation.path_of(v2.id)); // 毎回、最初からやり直す
        const auto status =
            installation.update(v2.id, v2.archive->size(), [&](hako::BlockDevice& out) {
                StoppingDevice device(out, stops);
                const auto built = v2.build(device);
                stopped = device.stopped();
                return built;
            });
        CHECK_EQ(status.has_value(), !stopped);
        CHECK_EQ(title_of(Installation::open(dir.root).value()), stopped ? "one" : "two");
    }
    CHECK_EQ(stops, v2.manifest.pieces.size() + 1);

    // 頼んだものと違うアーカイブができたら、切り替えない
    const Release v3("three");
    Installation installation = Installation::open(dir.root).value();
    const auto wrong = installation.update(v3.id, v1.archive->size(),
                                           [&](hako::BlockDevice& out) { return v1.build(out); });
    CHECK(wrong.error() == Error::corrupt);
    CHECK_EQ(title_of(installation), "two");
}
```

実行中の差し替えは、2回続けて試します。2回目では、開いているファイルのあるアーカイブが、片づけの対象になります。

`code/ch30/tests/install_test.cpp`（抜粋）：

```cpp
HAKO_TEST("install: replace the archive while files are open") {
    const TempDir dir("install-live");
    Installation installation = Installation::open(dir.root).value();
    CHECK(Release("one").install(installation).has_value());

    const hako::VPath root;
    hako::Vfs vfs;
    std::shared_ptr<hako::FileSystem> used = installation.mount().value();
    CHECK(vfs.mount(root, used).has_value());
    const auto old_file = vfs.open(title).value();
    for (const char* text : {"two", "three"}) { // threeを入れると、oneは消す対象になる
        CHECK(Release(text).install(installation).has_value());
        const std::shared_ptr<hako::FileSystem> next = installation.mount().value();
        CHECK(vfs.mount(root, next).has_value());
        CHECK(vfs.unmount(root, *used).has_value());
        used = next;
        const auto new_file = vfs.open(title).value();
        CHECK_EQ(read_title(vfs, new_file), text);
        CHECK(vfs.close(new_file).has_value());
        CHECK_EQ(read_title(vfs, old_file), "one"); // 閉じるまで、開いたときの中身
    }
    CHECK(vfs.close(old_file).has_value());
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe install:
```

```text
[ ok ] install: a torn record leaves the older one
[ ok ] install: update, reopen and roll back
[ ok ] install: a failed update leaves the current version
[ ok ] install: replace the archive while files are open
4 run, 0 failed
```

## 設計を振り返る

**電源の遮断には、まだ穴があります。** この章の手順は、「アーカイブが確実に届いてから、記録を書く」という順序に頼っています。ところが、`StdFileDevice`の`flush`は、OSに渡すところまでしか約束しません（第12章）。OSが、記録を先に、アーカイブを後に保存装置へ書くかもしれません。その間に電源が落ちると、記録は新しい版を指しているのに、アーカイブが欠けていることになります。

プログラムの異常終了だけなら、この穴はありません。電源の遮断に対しては、第51章で、OSの機能を使った保存先に差し替えて対応します。上の手順は変わりません。

**起動に失敗する版への対策は、もう一段要ります。** 新しい版が、データの誤りで起動直後に落ちるとしたら、遊ぶ人は巻き戻しの画面までたどり着けません。記録に「まだ1度も正常に起動していない」という印を付け、2回続けて起動に失敗したら自動で戻す方法があります。

**容量は、2版分使います。** 100 GBのゲームで、1つ前の版を常に残すのは現実的ではないこともあります。正常に起動したことを確かめた時点で消す、という選び方もできます。

**版の古さは、確かめていません。** 配布元の代わりに、誰かが古い版のマニフェストを渡したら、古い版に戻ってしまいます。悪意のある入力への対策は、付録Gで扱います。

**ストアに任せられるなら、この章の処理は要りません。** ストアは、更新の途中のゲームを起動させません。自分でこれを作るのは、ストアを使わない配布、開発中の自動更新、遊んでいる間に裏で受け取る追加データなどの場合です。

## 演習

1. **確認**：位置0の記録が世代6で壊れていて、位置4096の記録が世代5で正しいとします。どの世代で起動しますか。次に書く記録の世代と、書く場所はどうなりますか。
2. **改造**：正常に起動したことを記録する`confirm`を加え、確認されていない版で`mount`が3回呼ばれたら、1つ前の版に戻るようにしてください。
3. **設計**：本体1個と、追加アーカイブ3個を重ねるゲームで、4個のどれを使うかをまとめて切り替えるには、記録をどう変えますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::filesystem::rename](https://en.cppreference.com/w/cpp/filesystem/rename)
- [Microsoft Learn：CreateFileW](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew)（ファイルを開くときの、共有の指定）
