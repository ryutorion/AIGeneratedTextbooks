# 第24章　形式を固定し、検査ツールを作る

## この章で作るもの

第16章から、アーカイブの形式を少しずつ変えてきました。変えるたびに、前の形式のファイルは読めなくなりました。開発中なら作り直せば済みますが、遊ぶ人の手元にあるファイルは、そうはいきません。

この章では、必要な項目をそろえて形式の番号を1とし、以後は変えないことにします。あわせて、中身の一覧を表示し、破損を探すツール`hako-inspect`を作ります。

## 問題：壊れていることに、いつ気づくか

いまのアーカイブは、ヘッダーが壊れていればマウントで失敗します。しかし、データが1バイトだけ変わっていても、読み込みは成功します。敵の体力が変な値になったり、展開が範囲の外を読んでゲームが落ちたりして、初めて異常に気づきます。

第3章で決めたとおり、読み込みのたびに確かめることはしません。その代わり、**必要なときに全体を調べられる道具**を用意します。

必要なときとは、次のような場面です。

- 作った直後に、配布してよいかを確かめる
- 遊ぶ人から「落ちる」と報告があったとき、ファイルの破損かどうかを切り分ける
- パッチを当てた後で、正しくできたかを確かめる

### 大きさだけで分かる破損

コピーが途中で止まったファイルは、よくある破損の1つです。ヘッダーはファイルの先頭にあるので、途中まででも正しく読めてしまいます。

ヘッダーに全体の大きさを書いておけば、実際の大きさと比べるだけで気づけます。これは1回の比較で済むので、マウントのたびに確かめます。

## 考え方：形式を固定する

### 後から足せるものと、足せないもの

固定した後で困らないように、この先の章で必要になる項目も、場所を決めておきます。

- `base_id`：追加アーカイブが、どのアーカイブの上に重なるか（第26章）
- `flags`：ファイルを削除したという印など（第26章）
- `content_version`：ゲーム側が付ける版の番号。ライブラリは解釈しない

それでも足りなくなることに備えて、20バイトの予約領域を置き、0を書いておきます。

### ヘッダー

全体を128バイトにしました。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | `magic` | `HAKOARC`と0 |
| 8 | u32 | `version` | 1 |
| 12 | u32 | `header_size` | 128 |
| 16 | u64 | `file_size` | アーカイブ全体の大きさ |
| 24 | u64 | `toc_offset` | 目次の位置 |
| 32 | u64 | `toc_size` | 目次の大きさ |
| 40 | u64×2 | `toc_hash` | 目次のハッシュ。中身のIDを兼ねる |
| 56 | u64×2 | `base_id` | 土台のID。単独で使うなら0 |
| 72 | u32 | `entry_count` | ファイルの数 |
| 76 | u32 | `dir_count` | ディレクトリの数 |
| 80 | u32 | `chunk_count` | チャンクの数 |
| 84 | u32 | `slot_count` | 検索の枠の数 |
| 88 | u32 | `names_size` | 名前の部分の大きさ |
| 92 | u32 | `chunk_size` | 展開後のチャンクの大きさ |
| 96 | u32 | `asset_align` | データの先頭をそろえる区切り |
| 100 | u32 | `content_version` | ゲーム側の版の番号 |
| 104 | u8[20] | `reserved` | 0 |
| 124 | u32 | `header_crc` | 先頭124バイトのCRC32C |

`archive-demo`の出力です。0x7cの4バイトが、ヘッダー全体の検査値です。

```text
00000000  48 41 4b 4f 41 52 43 00 01 00 00 00 80 00 00 00  HAKOARC.........
00000010  60 01 00 00 00 00 00 00 a0 00 00 00 00 00 00 00  `...............
00000020  c0 00 00 00 00 00 00 00 a8 37 c5 79 75 b4 15 0c  .........7.yu...
00000030  a3 4d 61 5c 5f 4a bc c8 00 00 00 00 00 00 00 00  .Ma\_J..........
00000040  00 00 00 00 00 00 00 00 02 00 00 00 02 00 00 00  ................
00000050  02 00 00 00 08 00 00 00 10 00 00 00 00 00 01 00  ................
00000060  10 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
00000070  00 00 00 00 00 00 00 00 00 00 00 00 73 16 f7 52  ............s..R
00000080  68 61 6b 6f 21 21 00 00 00 00 00 00 00 00 00 00  hako!!..........
00000090  68 65 6c 6c 6f 00 00 00 00 00 00 00 00 00 00 00  hello...........
000000a0  ef b8 15 bd 31 36 21 0f 05 00 00 00 00 00 00 00  ....16!.........
000000b0  01 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00  ................
000000c0  13 ec 4d 45 74 1e 1e 47 06 00 00 00 00 00 00 00  ..MEt..G........
000000d0  00 00 00 00 05 00 00 00 07 00 02 00 00 00 00 00  ................
000000e0  00 00 00 00 01 00 00 00 01 00 00 00 01 00 00 00  ................
000000f0  0c 00 00 00 00 00 00 00 01 00 00 00 01 00 00 00  ................
00000100  02 00 00 00 00 00 00 00 0c 00 00 00 01 00 00 00  ................
00000110  80 00 00 00 00 00 00 00 06 00 00 00 dc 6f ae 94  .............o..
00000120  90 00 00 00 00 00 00 00 05 00 00 00 4c bb 71 9a  ............L.q.
00000130  61 2e 74 78 74 64 2f 62 2e 74 78 74 64 00 00 00  a.txtd/b.txtd...
00000140  00 00 00 00 00 00 00 00 00 00 00 00 02 00 00 00  ................
00000150  00 00 00 00 00 00 00 00 00 00 00 00 01 00 00 00  ................
d/b.txt: hako!!
```

### `toc_hash`が中身のIDになる理由

`toc_hash`は目次のハッシュです。データそのものは含んでいません。それでもIDとして使えるのは、目次の中に、すべてのチャンクのCRC32Cが書かれているからです。データが変わればCRC32Cが変わり、目次が変わり、`toc_hash`が変わります。

ただし、CRC32Cは32ビットです。大きさも位置も同じまま、中身だけが変わり、しかもCRC32Cが偶然一致すると、IDは変わりません。1個のチャンクだけが変わる場合で、約43億分の1です。本書は、この確率を受け入れます。

### どこまで調べられるか

| 確かめるもの | 使うもの | いつ |
|---|---|---|
| ヘッダー | CRC32C | マウントのたび |
| 全体の大きさ | `file_size` | マウントのたび |
| 目次 | 128ビットのハッシュ | 検査のとき |
| 各チャンク | CRC32C | 検査のとき |
| チャンクの間のすき間 | なし | 確かめない |

すき間は、どこからも読まれません。変わっていてもゲームに影響しないので、調べる対象から外します。

## 実装

`code/ch24`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_format.hpp` | 形式version 1 |
| `src/archive_writer.cpp` | 加えた項目を書く |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | 大きさの確認、`verify`、`for_each_file` |
| `tools/hako_inspect.cpp` | 一覧と検査のツール |
| `examples/flip_byte.cpp` | ファイルの1バイトを壊す |
| `tests/inspect_tool_test.cmake` | ツールを通しで動かすテスト |

### 段階1：大きさを確かめる

`code/ch24/src/archive_fs.cpp`（抜粋）：

```cpp
    if (from.size() != header->file_size) {
        return fail(Error::corrupt); // コピーが途中で止まったファイルなど
    }
```

### 段階2：全体を調べる

`code/ch24/src/archive_fs.cpp`（抜粋）：

```cpp
Status ArchiveFs::verify(FunctionRef<void(const std::string&)> report) const {
    if (const Status toc = verify_toc(); !toc) {
        if (toc.error() != Error::corrupt) {
            return toc;
        }
        report("table of contents: hash mismatch");
        return {}; // 目次を信用できないので、この先は調べられない
    }
    std::vector<bool> checked(chunks_.size()); // 重複排除で、同じチャンクを指すことがある
    std::vector<std::byte> stored;
    for (const EntryRecord& entry : entries_) {
        const std::string_view path = full_path(entry);
        if (find(path_id(path)) != &entry) {
            report(std::format("{}: cannot be found by its path", path));
        }
        for (std::size_t i = 0; i < chunk_count_of(entry); ++i) {
            const std::size_t index = entry.first_chunk + i;
            if (checked[index]) {
                continue;
            }
            checked[index] = true;
            const ChunkRecord& chunk = chunks_[index];
            stored.resize(chunk.stored_size);
            HAKO_TRY(device_->read_at(chunk.offset, stored));
            if (crc32c(stored) != chunk.crc) {
                report(std::format("{}: chunk {}: checksum mismatch", path, i));
            }
        }
    }
    return {};
}
```

最初に目次を確かめます。目次が壊れていると、チャンクの位置も信用できません。その場合は、続きを調べずに終わります。

見つけた問題は、戻り値ではなく`report`で知らせます。1個見つけたところで止めず、壊れているファイルの名前をすべて出すためです。`Status`の失敗は、読み込み自体ができなかった場合だけに使います。

「パスで見つけられるか」も確かめています。目次のハッシュが合っていれば、作成ツールが書いたとおりだと言えますが、作成ツールの間違いは見つけられません。検索の枠が正しくできているかは、実際に探してみるのが確実です。

### 段階3：ツール

`hako-inspect`は、この関数を呼んで結果を表示するだけです。

`code/ch24/tools/hako_inspect.cpp`（抜粋）：

```cpp
int main(int argc, char** argv) {
    const std::string_view command = argc == 3 ? argv[1] : "";
    if (command != "list" && command != "verify") {
        print("usage: hako-inspect list|verify <archive>");
        return 2;
    }
    const auto archive =
        hako::StdFileDevice::open(argv[2], hako::OpenMode::read_only).and_then([](auto device) {
            return hako::ArchiveFs::mount(std::move(device));
        });
    if (!archive) {
        print(std::format("error: cannot open {}: {}", argv[2], to_string(archive.error())));
        return 1;
    }
    if (command == "list") {
        print_list(**archive);
        return 0;
    }
    std::size_t problems = 0;
    const auto done = (*archive)->verify([&](const std::string& problem) {
        print(problem);
        ++problems;
    });
    if (!done) {
        print(std::format("error: cannot finish: {}", to_string(done.error())));
        return 1;
    }
    print(problems == 0 ? "no problems found" : std::format("{} problems found", problems));
    return problems == 0 ? 0 : 1;
}
```

問題がなければ終了コード0、あれば1を返します。ビルドの自動処理で、そのまま合否の判定に使えます。

3個のファイルから作ったアーカイブで動かしました。`script.txt`は、`src/archive_fs.cpp`をコピーしたものです。

```powershell
.\out\msvc\tools\Release\hako-pack.exe assets game.hako
.\out\msvc\tools\Release\hako-inspect.exe list game.hako
```

```text
3 files, 8472 bytes (0 duplicate) -> 4696 bytes, id 05845bf4e6b62999b6e4a65ca57e53b0
version 1, content version 0, id 05845bf4e6b62999b6e4a65ca57e53b0
3 files, 2 directories, 3 chunks of 65536 bytes, 4696 bytes in total
      offset       stored         size  path
         128            5            5  readme.txt
         144         4265         8457  script.txt
        4416           10           10  ui/title.txt
```

`script.txt`は、8,457バイトが4,265バイトに縮んでいます。短い2個は、そのまま入っています。

次は、検査を行い、200バイト目を反転させてから、もう一度検査した結果です。

```powershell
.\out\msvc\tools\Release\hako-inspect.exe verify game.hako
.\out\msvc\examples\Release\flip-byte.exe game.hako 200
.\out\msvc\tools\Release\hako-inspect.exe verify game.hako
```

```text
no problems found
script.txt: chunk 0: checksum mismatch
1 problems found
```

## テスト

壊れたファイルの名前が正しく出ることを確かめます。

`code/ch24/tests/archive_test.cpp`（抜粋）：

```cpp
HAKO_TEST("archive: verify names the damaged file") {
    const auto device = build({{"a", "same"}, {"b", "same"}, {"c", "other"}});
    const auto fs = ArchiveFs::mount(device).value();
    const auto problems = [&] {
        std::string all;
        CHECK(fs->verify([&](const std::string& problem) { all += problem + "\n"; }).has_value());
        return all;
    };
    CHECK_EQ(problems(), std::string());

    const auto flip = [&](std::uint64_t offset) {
        std::array<std::byte, 1> byte{};
        CHECK(device->read_at(offset, byte).has_value());
        byte[0] = ~byte[0];
        CHECK(device->write_at(offset, byte).has_value());
    };
    const std::uint64_t data = fs->locate("c"_vp)->offset;
    flip(data);
    CHECK_EQ(problems(), std::string("c: chunk 0: checksum mismatch\n"));
    flip(data);
    flip(fs->locate("b"_vp)->offset); // aとbは同じデータを共有している。報告は1回
    CHECK_EQ(problems(), std::string("a: chunk 0: checksum mismatch\n"));
    flip(device->size() - 1);
    CHECK_EQ(problems(), std::string("table of contents: hash mismatch\n"));
}
```

`a`と`b`は中身が同じなので、第20章の重複排除によって同じチャンクを指しています。同じ場所を2回読まないように、報告は最初の1回だけです。

ツールのテストは、CMakeのスクリプトで書きました。作成、一覧、検査を順に実行し、1バイト壊すと検査が失敗することまで確かめます。

`code/ch24/tests/inspect_tool_test.cmake`（抜粋）：

```cmake
run(0 "2 files" ${PACK} ${DIR}/assets ${DIR}/game.hako)
run(0 "10  ui/title.txt" ${INSPECT} list ${DIR}/game.hako)
run(0 "no problems found" ${INSPECT} verify ${DIR}/game.hako)
run(0 "" ${DAMAGE} ${DIR}/game.hako 128)
run(1 "readme.txt: chunk 0: checksum mismatch" ${INSPECT} verify ${DIR}/game.hako)
run(1 "cannot open" ${INSPECT} verify ${DIR}/missing.hako)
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
[ ok ] archive: verify names the damaged file
[ ok ] archive: deep and wide directories
[ ok ] archive: compressed files can be read from any position
[ ok ] archive: data that does not shrink is stored as is
10 run, 0 failed
```

## 設計を振り返る

**形式を変えたくなったら、どうするか。** 予約領域に入る変更で、古い読み手が無視しても困らないものなら、番号は1のままにできます。無視されると困る変更なら、番号を2にします。`ArchiveFs`は番号が違えば`bad_version`を返すので、間違って読むことはありません。

新しい読み手に古い形式も読ませるかは、別の判断です。ゲームのアーカイブは、実行ファイルと一緒に更新できます。両方を読む処理を抱え続けるより、パッチで新しい形式に置き換えるほうが簡単です。遊ぶ人が作るデータ、つまりセーブデータでは、そうはいきません。第49章で扱います。

**すべての読み込みで検査する設計もあります。** ZFSやBtrfsのような、OSのファイルシステムが行っています。長く保存するデータや、壊れたことに早く気づく必要がある用途に向きます。ゲームのデータは、壊れていれば配布元から取り直せます。

**署名を付ける設計もあります。** ハッシュは、わざと書き換えられたことを見つける役には立ちません。中身を書き換えた人が、ハッシュも計算し直せるからです。改ざんを防ぐ方法は付録Gで触れます。

これで、読み込み用のアーカイブは完成です。次の部では、すでに配布したアーカイブを、小さなパッチで更新する方法を考えます。

## 演習

1. **確認**：上のダンプの`0xa0`から始まる項目について、`size`、`first_chunk`、`name_offset`、`name_length`を読み取ってください。その中身は、どの位置にありますか。
2. **改造**：`hako-inspect`に、1個のファイルを取り出す`extract <archive> <path> <output>`を加えてください。
3. **設計**：100 GBのゲームの検査に、10分かかるとします。遊ぶ人が「ファイルの検査」を選んだとき、待ち時間を短くする方法を考えてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [OpenZFS Documentation：Checksums](https://openzfs.github.io/openzfs-docs/Basic%20Concepts/Checksums.html)（読むたびに検査値を確かめるファイルシステムの例）
