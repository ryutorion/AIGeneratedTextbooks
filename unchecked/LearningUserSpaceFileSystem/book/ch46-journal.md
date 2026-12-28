# 第46章　ジャーナル

## この章で作るもの

いくつもの場所の書き換えを、「全部が行われる」か「何も行われない」かの、どちらかにします。前章で壊れた操作が、1つも壊れなくなります。

使うのは、**ジャーナル（journal）**です。本来の場所を書き換える前に、書き換える内容を別の場所にまとめて書いておく仕組みで、**先行書き込みログ（write-ahead log）**とも呼びます。

## 問題：書き込みは1つずつ、変更はひとまとまり

前章で見たとおり、ファイルを1つ置き換えるだけでも、ビットマップとinode表の2か所が変わります。名前の変更では、ディレクトリも加わります。

保存先が約束してくれるのは、小さな単位の書き込みと、`flush`だけです。離れた複数の場所を、一度に変える方法はありません。

では、1か所への書き込みだけで、「変更した」「していない」を切り替えられないでしょうか。

## 考え方

### 先に、別の場所に書く

変更後のブロックを、いきなり本来の場所に書くのをやめます。先に、イメージの中の決まった場所、ジャーナルに書きます。

1. 新しいファイルの中身を、空きブロックに書く
2. `flush`する
3. 変更後の管理情報を、まとめてジャーナルに書く
4. `flush`する。**これが終わったら、確定**
5. 同じ内容を、本来の場所に書く

どこで電源が落ちても、次の2つのどちらかになります。

- **手順4が終わる前**：ジャーナルは書きかけ。本来の場所には、まだ何も書いていない。前の状態のまま
- **手順4が終わった後**：ジャーナルに、変更の全部がそろっている。本来の場所が中途半端でも、ジャーナルから書き直せばよい

次にマウントするとき、ジャーナルを調べ、そろっていれば本来の場所に書きます。

```mermaid
flowchart TD
    m["マウント"] --> q{"ジャーナルが<br/>そろっているか"}
    q -->|はい| r["本来の場所に、もう一度書く"] --> n["新しい状態"]
    q -->|いいえ| o["何もしない<br/>（前の状態）"]
```

### そろっているかを、どう判断するか

ジャーナルの全体に、CRC32Cを付けます。書いている途中で切れていれば、値が合いません。

完成の印を別に書いて、`flush`をもう1回する方法もあります。チェックサムを使えば、内容と印を1回の書き込みで済ませられます。書きかけの内容が、偶然に正しい値になる確率は、約43億分の1です。

### 前のジャーナルを、いつ消してよいか

ジャーナルの場所は1つだけで、確定のたびに上書きします。上書きを始めると、前のジャーナルは読めなくなります。

そのとき、前回の手順5がまだ届いていなかったら、困ります。前の変更の一部だけが残ってしまいます。

手順2の`flush`が、これを防いでいます。新しいファイルの中身だけでなく、**前回の手順5で書いたもの**も、ここで届きます。そのため、手順5の後で`flush`する必要はありません。1回の確定に必要な`flush`は、2回です。

### 解放したブロックも、確定するまで使わない

ファイルを消して、同じブロックに別のファイルの中身を書いたとします。中身は、確定の前に直接書かれます。そこで電源が落ちると、消したはずのファイルは復活しますが、中身は上書きされています。

解放したブロックは、次に確定するまで割り当てに使わないことにします。

### ジャーナルの形

先頭の1ブロックがヘッダーです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | magic | `HAKOJNL\0` |
| 8 | u64 | sequence | 確定するたびに1つ増える番号 |
| 16 | u32 | block_count | 変更するブロックの数 |
| 20 | u32 | crc | このブロック（crcを0としたもの）と、続く内容の全部のCRC32C |
| 24 | u32[2] | reserved | 0 |
| 32 | u32[1016] | targets | それぞれの、本来の場所 |

次のブロックから、変更後の内容が、`targets`の順に並びます。

```text
[スーパー][写し][ジャーナル（既定64ブロック）][ビットマップ][inode表][データ     ]
```

## 実装

`code/ch46`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_format.hpp` | `JournalHeader`と、ジャーナルの場所 |
| `include/hako/save_volume.hpp`、`src/save_volume.cpp` | `commit`と`recover`。解放したブロックの扱い |
| `tests/crash_test.cpp` | 全部の位置で落としても壊れないことのテスト |

`write_back`は、`commit`という名前に変えました。`SaveFs`の側の変更は、この名前だけです。

### 段階1：確定する

`code/ch46/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::commit() {
    if (failed_) {
        return fail(Error::io);
    }
    if (changed_.empty()) {
        return {};
    }
    JournalHeader header{};
    if (changed_.size() >= super_.journal_blocks || changed_.size() > header.targets.size()) {
        discard();
        return fail(Error::no_space);
    }
    header.magic = journal_magic;
    header.sequence = sequence_ + 1;
    header.block_count = static_cast<std::uint32_t>(changed_.size());
    std::vector<std::byte> journal(save_block); // 先頭は、最後にヘッダーで埋める
    for (std::size_t i = 0; const auto& [block, bytes] : changed_) {
        header.targets[i++] = block;
        journal.insert(journal.end(), bytes.begin(), bytes.end());
    }
    const auto put_header = [&] { std::memcpy(journal.data(), &header, sizeof(header)); };
    put_header();
    header.crc = crc32c(journal);
    put_header();

    failed_ = true; // 最後まで進んだら戻す
    // 1. 新しいファイルの中身と、前回の手順3で書いたものを、先に届ける
    HAKO_TRY(device_->flush());
    // 2. 変更後の管理情報を、ジャーナルに書く。このflushが終わったら、確定
    HAKO_TRY(device_->write_at(position_of(super_.journal_start), journal));
    HAKO_TRY(device_->flush());
    // 3. 本来の場所にも書く。途中で止まっても、ジャーナルから、もう一度書ける
    for (const auto& [block, bytes] : changed_) {
        HAKO_TRY(device_->write_at(position_of(block), bytes));
    }
    failed_ = false;
    sequence_ = header.sequence;
    for (auto& [block, bytes] : changed_) {
        cached_[block] = std::move(bytes);
    }
    discard();
    return {};
}
```

ジャーナルは、1回の要求でまとめて書きます。ブロックが届く順番は分かりませんが、CRCが全体を守っているので、問題ありません。

失敗のしかたは、2つに分かれます。

- **`no_space`**：変更が多すぎて、ジャーナルに入らない。書く前に分かるので、何も変わっていないと約束できる
- **`io`**：書き込みや`flush`に失敗した。確定したかどうかは、分からない

2つ目は、あいまいさを隠さず、そのまま呼び出し側に伝えます。ジャーナルが届いたのに、返事だけが失敗したのかもしれません。この後で書き込みを続けると、どちらの状態の続きなのかが決まりません。そこで、以後の確定は全部失敗させます。マウントし直せば、ジャーナルを見て、どちらかに決まります。

### 段階2：マウントするときに、書き直す

`code/ch46/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::recover() {
    std::vector<std::byte> journal(save_block);
    HAKO_TRY(device_->read_at(position_of(super_.journal_start), journal));
    JournalHeader header;
    std::memcpy(&header, journal.data(), sizeof(header));
    if (header.magic != journal_magic || header.block_count >= super_.journal_blocks ||
        header.block_count > header.targets.size()) {
        return {}; // まだ一度も確定していないか、書いている途中で止まった
    }
    journal.resize((std::size_t{header.block_count} + 1) * save_block);
    const auto contents = std::span(journal).subspan(save_block);
    HAKO_TRY(device_->read_at(position_of(super_.journal_start + 1), contents));
    const std::uint32_t crc = std::exchange(header.crc, 0);
    std::memcpy(journal.data(), &header, sizeof(header));
    if (crc32c(journal) != crc) {
        return {}; // 書いている途中で止まった。前回までの変更は、本来の場所に届いている
    }
    for (std::size_t i = 0; i < header.block_count; ++i) {
        HAKO_TRY(device_->write_at(position_of(header.targets[i]),
                                   contents.subspan(i * save_block, save_block)));
    }
    sequence_ = header.sequence;
    return device_->flush();
}
```

CRCが合わなくても、エラーにはしません。書きかけのジャーナルは、「確定する前に電源が落ちた」という、起こってよい状態です。

### 段階3：解放を遅らせる

`code/ch46/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::release(Extent extent) {
    const auto forget = [&](std::map<std::uint32_t, Block>& blocks) {
        blocks.erase(blocks.lower_bound(extent.start),
                     blocks.lower_bound(extent.start + extent.count));
    };
    forget(cached_); // 次に使う人が、直接書くかもしれない
    forget(changed_);
    for (std::uint32_t i = 0; i < extent.count; ++i) {
        freed_.insert(extent.start + i);
    }
    return mark(extent, false);
}
```

ビットマップのビットは、すぐに0にします。ただし、割り当てのときに`freed_`を見て、そこを避けます。

### 段階4：ジャーナルを見る

`settings.txt`を`volume=7`で作り、`volume=8`に置き換えた後のジャーナルです。

```powershell
.\out\msvc\examples\Release\save-demo.exe
```

```text
journal: 2, bitmap: 66, inodes: 67, data: 83
00000000  48 41 4b 4f 4a 4e 4c 00 02 00 00 00 00 00 00 00  HAKOJNL.........
00000010  02 00 00 00 8e 82 1c 31 00 00 00 00 00 00 00 00  .......1........
00000020  42 00 00 00 43 00 00 00 00 00 00 00 00 00 00 00  B...C...........
```

2回目の確定で、2個のブロックを変えました。`0x42`（66番）がビットマップ、`0x43`（67番）がinode表です。

## もう一度、壊してみる

前章と同じプログラムを、この章のコードで動かします。

```powershell
.\out\msvc\examples\Release\crash-demo.exe
```

```text
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1400 |  698 |  702 |           0 |     0 |            0
create    |   1800 |  746 | 1054 |           0 |     0 |            0
remove    |   1400 |  530 |  870 |           0 |     0 |            0
rename    |   1800 |  556 | 1244 |           0 |     0 |            0
```

壊れたイメージは、なくなりました。どの位置で落としても、操作の前か後かの、どちらかです。

自動テストにも加えます。

`code/ch46/tests/crash_test.cpp`（抜粋）：

```cpp
HAKO_TEST("crash: every position leaves the old state or the new one") {
    const auto image = image_before_crash();
    for (const CrashCase& c : crash_cases) {
        const CrashResults results = try_every_crash(image, c.action, 50);
        CHECK_EQ(results.broken(), 0);
        CHECK(results.old_state > 0 && results.new_state > 0);
    }
}
```

2つ目の`CHECK`は、テスト自身の確認です。両方の状態が現れなければ、電源を落とす位置を正しくずらせていません。

```powershell
.\out\msvc\tests\Release\hako-tests.exe crash:
```

```text
[ ok ] crash: every position leaves the old state or the new one
1 run, 0 failed
```

## 費用を測る

```powershell
.\out\msvc\bench\Release\hako-bench.exe save-cost --rounds 15
```

| file size | writes | written KiB | flushes | median us | p99 us |
|---:|---:|---:|---:|---:|---:|
| 100 | 4.0 | 20.1 | 2.0 | 51 | 69 |
| 65536 | 4.0 | 84.0 | 2.0 | 51 | 69 |
| 1048576 | 4.0 | 1044.0 | 2.0 | 184 | 246 |

どちらも、この環境のWindowsでの、300回の結果です。

第44章と比べると、書き込みが1回、`flush`が1回、量が12 KiB増えました。増えたのは、ジャーナルのヘッダーと、管理ブロック2個の写しです。100バイトの置き換えは22マイクロ秒から51マイクロ秒になりました。増える量は、ファイルの大きさによりません。1 MiBでは、153マイクロ秒が184マイクロ秒になっただけです。

## 設計を振り返る

**管理情報は、2回書きます。** ジャーナルに1回、本来の場所に1回です。ファイルの中身は1回だけです。中身もジャーナルに入れる方式なら、中身を上書きする場合も守れます。その代わり、大きなファイルでも2回書くことになります。本書は、中身を必ず新しい場所に書くので、入れる必要がありません。

**`flush`の時間は、この測定に現れていません。** `StdFileDevice`の`flush`は、データをOSに渡すところまでです。本当に電源断に耐えるには、ドライブに届くまで待つ必要があります。第51章で、それを行う保存先を作り、もう一度測ります。

**ジャーナルの大きさが、1回の変更の上限になります。** 既定の64ブロックなら、63個の管理ブロックまで変えられます。大きなファイルを書いても、変わる管理ブロックは数個なので、ふつうは余ります。

**1つのジャーナルだけを使います。** 汎用のファイルシステムは、広いジャーナルに変更を次々と足していき、本来の場所への書き込みは後でまとめて行います。書き込みが続いても速いのですが、どこまで適用したかの管理が必要です。セーブは、たまにしか起こりません。

## 演習

1. **確認**：1回の`rename`で、ビットマップ、inode表の1ブロック、ディレクトリの2ブロックが変わりました。`commit`は、何回の書き込みと、合計何KiBを保存先に送りますか。
2. **改造**：手順2の`flush`を消して、`crash-demo`を動かしてください。次に、手順4の`flush`だけを消してください。それぞれ、どの操作が壊れますか。
3. **設計**：セーブデータの中身も、壊れていないかを確かめたいとします。CRCを、どこに置き、いつ計算し、いつ調べますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linux Kernel Documentation：ext4 Journal](https://www.kernel.org/doc/html/latest/filesystems/ext4/journal.html)
- [SQLite：Atomic Commit In SQLite](https://www.sqlite.org/atomiccommit.html)
