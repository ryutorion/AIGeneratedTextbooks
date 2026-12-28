# 第48章　壊れたイメージを調べる

## この章で作るもの

セーブ用イメージの矛盾を探すツール`hako-fsck`を作ります。名前は、ファイルシステムを検査する道具の、昔からの呼び名`fsck`（file system check）から取りました。

- 全部のファイルをたどり、二重に使われたブロックや、失われたブロックを見つける
- ファイルの中身を、チェックサムで確かめる
- どんなに壊れたイメージを渡しても、安全に終わる

## 問題：マウントできることは、正しいことではない

`SaveFs::mount`は、読むために必要なことだけを調べます。ビットマップが正しいかどうかは見ていません。第45章の「breaks later」は、マウントも読み込みもできるのに、次の書き込みで壊れる状態でした。

ジャーナルを入れたので、電源断では、もうそうならないはずです。しかし、次のような原因は残っています。

- `SaveFs`自身の間違い
- ドライブやメモリの故障で、値が変わった
- 外部のツールが、イメージを書き換えた

「セーブが壊れた」という報告を受けたとき、何がどう壊れているのかを調べる道具が必要です。

## 考え方

### 記録を、別の方法で作り直して比べる

ビットマップは、ほかの情報から計算できます。根から全部のファイルをたどり、使っているブロックを集めれば、「あるべきビットマップ」ができます。それと、記録されたビットマップを比べます。

```mermaid
flowchart LR
    root["根"] --> dirs["ディレクトリ"] --> inodes["inode"] --> blocks["使っている<br/>ブロック"]
    blocks --> c{"比べる"}
    bitmap["記録された<br/>ビットマップ"] --> c
```

食い違いには、2種類あります。

- **使用中の印があるのに、だれも使っていない**：その分だけ空きが減る。中身は壊れない
- **使っているのに、空きの印が付いている**：次の書き込みで上書きされる。危険

ほかにも、次の矛盾を調べます。

| 調べること | 起こりうる原因 |
|---|---|
| 1つのブロックを、2つのファイルが使っている | 空き領域の間違い |
| 名前が、空のinodeや、範囲外の番号を指す | 一部だけが書かれた |
| 使用中なのに、名前のないinodeがある | 項目だけが消えた |
| 1つのinodeを、2つの名前が指す | 名前の変更が途中で止まった |
| 大きさと、ブロックの数が合わない | 値の破損 |
| 中身のCRCが合わない | 中身の破損 |

### 信用しないで読む

本書のほかのコードは、入力が正しいことを前提にしています。検査ツールだけは、逆の立場で書きます。壊れたものを調べるための道具が、壊れたデータで異常終了したら、役に立ちません。

- 番号や位置は、使う前に、必ず範囲を確かめる
- 1度見たinodeは、もう1度たどらない。輪になっていても終わる
- 問題が見つかっても、そこで止まらず、調べられるところまで調べる

### ジャーナルを、メモリの中で適用する

検査は、イメージを書き換えてはいけません。原因を調べる前に証拠を変えてしまうからです。

一方で、確定したのに本来の場所に届いていない変更があれば、それを無視すると、正しいイメージを「壊れている」と報告してしまいます。そこで、ジャーナルの内容をメモリに読み、該当するブロックを読むときだけ、差し替えます。

## 実装

`code/ch48`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_check.hpp`、`src/save_check.cpp` | 検査 |
| `tools/hako_fsck.cpp` | コマンドラインのツール |
| `include/hako/save_format.hpp` | inodeの`reserved`を、中身のCRC`data_crc`にする |
| `tests/save_check_test.cpp`、`tests/fsck_tool_test.cmake` | テスト |

### 段階1：中身のCRCを残す

`write_contents`で、中身のCRC32Cを計算し、inodeの最後の4バイトに入れます。ふだんの読み込みでは調べません。検査と、次章で「前のセーブに戻すか」を決めるときに使います。

### 段階2：全体の形を確かめる

`code/ch48/src/save_check.cpp`（抜粋）：

```cpp
    // CRCが合っていても、値がおかしければ使わない。後の計算は、この結果を信じて行う
    bool has_valid_layout(const SuperBlock& super) const {
        const auto after = [](std::uint32_t start, std::uint32_t blocks) {
            return std::uint64_t{start} + blocks;
        };
        return super.block_size == save_block &&
               std::uint64_t{super.block_count} * save_block <= device_.size() &&
               super.journal_start == 2 && super.journal_blocks >= 2 &&
               super.bitmap_start == after(super.journal_start, super.journal_blocks) &&
               std::uint64_t{super.bitmap_blocks} * save_block * 8 >= super.block_count &&
               super.inode_start == after(super.bitmap_start, super.bitmap_blocks) &&
               super.inode_blocks >= 1 &&
               super.data_start == after(super.inode_start, super.inode_blocks) &&
               super.data_start < super.block_count;
    }
```

ここで確かめた値は、後の計算でそのまま使います。初めに1か所で確かめておくと、後のコードに、範囲の検査が散らばりません。

### 段階3：使っているブロックを集める

`code/ch48/src/save_check.cpp`（抜粋）：

```cpp
    void claim(Extent extent, std::uint32_t number) {
        for (std::uint32_t block = extent.start; block < extent.start + extent.count; ++block) {
            if (owner_[block] != no_owner) {
                problem("block {}: used by both inode {} and inode {}", block, owner_[block],
                        number);
            }
            owner_[block] = number;
        }
    }
```

`code/ch48/src/save_check.cpp`（抜粋）：

```cpp
    // inodeの使うブロックを記録し、中身の場所を返す。たどれなければ空
    Result<std::vector<Extent>> claim_contents(std::uint32_t number, const Inode& inode) {
        std::vector<Extent> extents;
        const std::size_t inside = inode.extents.size();
        if (inode.extent_count > inside + overflow_extents) {
            problem("inode {}: too many extents", number);
            return extents;
        }
        for (std::uint32_t i = 0; i < inode.extent_count && i < inside; ++i) {
            extents.push_back(inode.extents[i]);
        }
        if (inode.extent_count > inside) {
            if (!in_data_area({inode.overflow, 1})) {
                problem("inode {}: the extent block is outside the image", number);
                return std::vector<Extent>();
            }
            claim({inode.overflow, 1}, number);
            const auto block = read(inode.overflow);
            HAKO_TRY(block);
            for (std::size_t i = inside; i < inode.extent_count; ++i) {
                extents.push_back(object_at<Extent>(*block, i - inside));
            }
        }
        std::uint64_t blocks = 0;
        for (const Extent& extent : extents) {
            if (!in_data_area(extent)) {
                problem("inode {}: contents are outside the image", number);
                return std::vector<Extent>();
            }
            claim(extent, number);
            blocks += extent.count;
        }
        if (blocks != inode.size / save_block + (inode.size % save_block != 0)) {
            problem("inode {}: {} bytes in {} blocks", number, inode.size, blocks);
            return std::vector<Extent>();
        }
        return extents;
    }
```

`SaveVolume::extents`と似ていますが、失敗を返す代わりに、問題を記録して先へ進みます。

### 段階4：ビットマップと比べる

`code/ch48/src/save_check.cpp`（抜粋）：

```cpp
    // 使われているブロックを全部集めたので、ビットマップを作り直せる。記録と比べる
    Status check_bitmap() {
        enum class Difference : std::uint8_t { none, lost, dangerous };
        Difference current = Difference::none;
        std::uint32_t begin = 0;
        const auto end_run = [&](std::uint32_t end) {
            if (current == Difference::lost) {
                problem("blocks {} to {}: marked as used, but nothing uses them", begin, end - 1);
            } else if (current == Difference::dangerous) {
                problem("blocks {} to {}: in use, but marked as free", begin, end - 1);
            }
        };
        Block bits;
        for (std::uint32_t block = 0; block < super_.block_count; ++block) {
            const std::uint32_t bit = block % (save_block * 8);
            if (bit == 0) {
                auto next = read(super_.bitmap_start + block / (save_block * 8));
                HAKO_TRY(next);
                bits = std::move(*next);
            }
            const bool marked = (bits[bit / 8] & (std::byte{1} << (bit % 8))) != std::byte{0};
            const bool used = owner_[block] != no_owner;
            report_.used_blocks += used;
            const Difference difference = marked == used ? Difference::none
                                          : marked       ? Difference::lost
                                                         : Difference::dangerous;
            if (difference != current) {
                end_run(block);
                current = difference;
                begin = block;
            }
        }
        end_run(super_.block_count);
        return {};
    }
```

食い違いが続く範囲を、1行にまとめて報告します。1ブロックずつ報告すると、大切な行が埋もれるからです。

### 段階5：ツールとして使う

イメージを作り、検査します。

```powershell
.\out\msvc\examples\Release\save-demo.exe save.img
```

```powershell
.\out\msvc\tools\Release\hako-fsck.exe save.img
```

```text
3 files, 2 directories, 88 of 4096 blocks used
no problems found
```

1バイトを反転して、もう一度調べます。`flip-byte`は、第24章で使ったものです。

```powershell
.\out\msvc\examples\Release\flip-byte.exe save.img 344070
```

```powershell
.\out\msvc\tools\Release\hako-fsck.exe save.img
```

```text
slot1/player.dat: contents do not match the checksum
3 files, 2 directories, 88 of 4096 blocks used
1 problems found
```

問題があれば、終了コードは1です。

## テスト

それぞれの矛盾を、わざと作って見つけられるかを確かめます。

`code/ch48/tests/save_check_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save check: find each kind of damage") {
    using hako::SaveVolume;
    CHECK_EQ(first_problem([](SaveVolume& volume) {
                 auto inode = volume.inode(inode_named_player(volume)).value();
                 inode.extents[0].count = 60;
                 CHECK(volume.set_inode(inode_named_player(volume), inode).has_value());
             }),
             "inode 2: contents are outside the image");
    CHECK_EQ(first_problem([](SaveVolume& volume) {
                 auto inode = volume.inode(inode_named_player(volume)).value();
                 inode.size = 1;
                 CHECK(volume.set_inode(inode_named_player(volume), inode).has_value());
             }),
             "inode 2: 1 bytes in 3 blocks");
    CHECK_EQ(first_problem([](SaveVolume& volume) {
                 CHECK(volume.set_inode(inode_named_player(volume), {}).has_value());
             }),
             "slot1/player: points to an unused inode 2");
    CHECK_EQ(first_problem([](SaveVolume& volume) {
                 const auto inode = volume.write_contents(text_bytes("lost")).value();
                 CHECK(volume.set_inode(20, inode).has_value());
             }),
             "inode 20: in use, but has no name");
    CHECK(first_problem([](SaveVolume& volume) {
              CHECK(volume.allocate(5).has_value());
          }).ends_with("marked as used, but nothing uses them"));
    CHECK(first_problem([](SaveVolume& volume) {
              const auto inode = volume.inode(inode_named_player(volume)).value();
              CHECK(volume.release(inode.extents[0]).has_value());
          }).ends_with("in use, but marked as free"));
}
```

検査ができたので、電源断のテストを、もう一段厳しくできます。前章までは、「読める」「続けて使える」ことを確かめていました。今度は、「どこにも矛盾がない」ことを確かめます。

`code/ch48/tests/save_check_test.cpp`（抜粋）：

```cpp
// 電源断の後は、使えるだけでなく、どこにも矛盾がない
HAKO_TEST("save check: no problems after any power loss") {
    const auto image = image_before_crash();
    for (const CrashCase& c : crash_cases) {
        for (std::uint64_t position = 1; position <= 8; ++position) {
            const auto device = std::make_shared<hako::FaultInjectionDevice>(image);
            const auto fs = hako::SaveFs::mount(device).value();
            device->crash_after(position);
            static_cast<void>(c.action(*fs));
            for (std::uint64_t seed = 0; seed < 50; ++seed) {
                const auto problems = problems_in(device->after_power_loss(seed));
                CHECK_EQ(problems.empty() ? "" : problems.front(), "");
            }
        }
    }
}
```

最後は、検査そのもののテストです。管理情報をでたらめに壊したイメージを3,000個作り、どれでも安全に終わることを確かめます。このテストは、AddressSanitizerを付けたビルドでも実行します。

`code/ch48/tests/save_check_test.cpp`（抜粋）：

```cpp
// でたらめに壊しても、検査は安全に終わる。問題なしと言ったなら、本当に読める
HAKO_TEST("save check: random damage never confuses the checker") {
    const auto healthy = image_before_crash();
    const std::size_t metadata = std::size_t{20} * hako::save_block;
    int found = 0;
    for (std::uint64_t seed = 0; seed < 3000; ++seed) {
        std::mt19937_64 random(seed);
        auto image = healthy;
        // ジャーナルが生きていると、壊した場所が直されてしまうので、半分は消しておく
        if (seed % 2 == 0) {
            std::fill_n(image.begin() + 2 * hako::save_block, 64, std::byte{0});
        }
        for (std::uint64_t i = 0; i < 1 + random() % 4; ++i) {
            const std::uint64_t value = random();
            const std::size_t at = random() % (metadata / 4) * 4;
            // 小さな値も、大きな値も入れる
            const std::uint32_t word = static_cast<std::uint32_t>(value >> (random() % 32));
            std::memcpy(image.data() + at, &word, sizeof(word));
        }
        if (problems_in(image).empty()) {
            CHECK(contents_of(image).has_value());
        } else {
            ++found;
        }
    }
    CHECK(found > 0);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save check:"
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
25 run, 0 failed
```

## 設計を振り返る

**直す機能は作りませんでした。** 自動で直すツールは、判断を間違えると、助かるはずのデータを消します。二重に使われたブロックは、どちらのファイルのものでしょうか。ツールには分かりません。直すなら、読めるファイルを別のイメージに写すのが、いちばん安全です。

**ただし、ビットマップだけは作り直せます。** ほかの矛盾がなければ、計算した値で置き換えて構いません。演習にしました。

**検査を、起動のたびには行いません。** 全部のファイルを読むので、時間がかかります。セーブに失敗した後や、開けないときに使う道具です。配布するゲームに、検査だけを入れておき、結果を報告してもらう使い方もできます。

**悪意のあるイメージへの備えは、これで完全ではありません。** 検査を通ったイメージが、ゲームにとって正しいとは限りません。改造されたセーブデータの扱いは、付録Gで説明します。

## 演習

1. **確認**：`blocks 90 to 92: in use, but marked as free`と報告されました。このイメージに、12 KiBのファイルを書くと、何が起こりますか。書く前に、できることは何ですか。
2. **改造**：ほかに問題がないときだけ、ビットマップを作り直す`--repair-bitmap`を加えてください。途中で電源が落ちても安全な方法で書きます。
3. **設計**：遊んでいる人から、`hako-fsck`の結果を送ってもらうとします。結果に含めると役に立つ情報と、含めないほうがよい情報は何ですか。

解答例は[付録E](appendix-e.md)にあります。
