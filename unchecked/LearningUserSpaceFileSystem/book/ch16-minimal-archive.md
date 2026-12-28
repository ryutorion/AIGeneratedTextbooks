# 第16章　最小のアーカイブ

## この章で作るもの

第3部で、バイト列を保存し、並びを固定し、壊れたことに気づき、まとめて読む道具がそろいました。

この章では、それらを組み合わせてアーカイブを作ります。たくさんのファイルを1個にまとめ、`Vfs`にマウントして、仮想パスで読めるようにします。

## 問題：ばらファイルの費用は、個数で決まる

第3章で、小さなファイルを読む時間の大半は、開いて閉じる費用だと分かりました。第8章の`HostDirFs`は、起動時にディレクトリを調べる費用も払います。1,000個のファイルで、この章の測定では2.6ミリ秒でした。ファイルが増えれば、その分だけ延びます。

第1章では、1個のファイルに複数の内容を詰め、位置を覚えておけば取り出せることを確かめました。しかし、位置の一覧はプログラムの中にありました。別のプログラムが読むには、一覧もファイルの中に入れる必要があります。

## 考え方：3つの部分に分ける

アーカイブは3つの部分からなります。

```mermaid
flowchart LR
    H["ヘッダー<br/>64バイト"] --- D["データ<br/>ファイルの中身を順に"] --- T["目次<br/>項目の表と名前"]
    H -.->|"toc_offset"| T
    T -.->|"offset"| D
```

**目次（table of contents、TOC）**は、どのファイルがどこに何バイトあるかの一覧です。ヘッダーは目次の場所を示し、目次はデータの場所を示します。

目次を末尾に置くのは、データを書き終えるまで、項目の数も位置も決まらないからです。末尾なら、データを順に書いていき、最後に目次を足すだけで済みます。目次が大きくなっても、データの位置はずれません。この性質は、第27章でパッチを小さくするときにも効いてきます。

### ヘッダー（64バイト）

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | magic | `HAKOARC`と0 |
| 8 | u32 | version | 0（開発中） |
| 12 | u32 | entry_count | ファイルの数 |
| 16 | u64 | toc_offset | 目次の位置 |
| 24 | u64 | toc_size | 目次のサイズ |
| 32 | u64[2] | toc_hash | 目次の128ビットハッシュ |
| 48 | u32 | names_size | 名前の部分のサイズ |
| 52 | u32[2] | reserved | 0 |
| 60 | u32 | header_crc | 先頭60バイトのCRC32C |

`version`を0にしたのは、この形式がまだ変わるからです。第23章まで章ごとに項目を足し、第24章で1として固定します。それまでのアーカイブは、別の章のプログラムでは読めません。

### 目次

目次の前半は、1ファイル32バイトの`EntryRecord`の配列です。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u64 | path_hash | パスのXXH64 |
| 8 | u64 | offset | データの位置 |
| 16 | u64 | size | データのサイズ |
| 24 | u32 | name_offset | 名前の部分の中での位置 |
| 28 | u32 | name_length | 名前の長さ |

後半は、すべてのパスをつないだ文字列です。長さの違う名前を別の場所にまとめたので、`EntryRecord`は固定の大きさのままです。第15章の`read_array`で、1回で読めます。

実行時の検索はハッシュだけで行います。それでも名前を入れておくのは、一覧を表示するためと、問題が起きたときに中身を調べるためです。

### 実際のバイト列

`examples/archive_demo.cpp`は、`d/b.txt`、`a.txt`の順に2個のファイルを追加します。

```powershell
.\out\msvc\examples\Release\archive-demo.exe
```

```text
00000000  48 41 4b 4f 41 52 43 00 00 00 00 00 02 00 00 00  HAKOARC.........
00000010  4b 00 00 00 00 00 00 00 4c 00 00 00 00 00 00 00  K.......L.......
00000020  cb 3d 3f a3 3c 55 b3 ee 96 46 8b 31 ac 0e 08 85  .=?.<U...F.1....
00000030  0c 00 00 00 00 00 00 00 00 00 00 00 da a4 0d c0  ................
00000040  68 61 6b 6f 21 21 68 65 6c 6c 6f ef b8 15 bd 31  hako!!hello....1
00000050  36 21 0f 46 00 00 00 00 00 00 00 05 00 00 00 00  6!.F............
00000060  00 00 00 00 00 00 00 05 00 00 00 13 ec 4d 45 74  .............MEt
00000070  1e 1e 47 40 00 00 00 00 00 00 00 06 00 00 00 00  ..G@............
00000080  00 00 00 05 00 00 00 07 00 00 00 61 2e 74 78 74  ...........a.txt
00000090  64 2f 62 2e 74 78 74                             d/b.txt
d/b.txt: hako!!
```

位置`0x40`から、データの`hako!!`と`hello`が、追加した順に並んでいます。目次は`0x4b`からです。ヘッダーの`0x10`にも、`4b`が入っています。

目次の項目は、パスの順に並べ替えてあります。最初の項目は`a.txt`で、位置`0x46`、サイズ5です。

目次は、8の倍数でない位置から始まっています。メモリに読み込む先は`std::vector`なので、ファイル内の位置がそろっていなくても問題ありません。

## 実装

`code/ch16`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_format.hpp` | 形式 |
| `include/hako/archive_writer.hpp`、`src/archive_writer.cpp` | 作る側 |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | 読む側 |
| `tests/archive_test.cpp`、`examples/archive_demo.cpp` | テストと例 |
| `bench/archive_read.*` | ばらファイルとの比較 |

### 段階1：形式を書く

`code/ch16/include/hako/archive_format.hpp`：

```cpp
#pragma once
// アーカイブのオンディスク形式。
// [ヘッダー][データ][目次]  目次 = EntryRecord[entry_count]、名前をつないだ文字列
#include "hako/hash128.hpp"
#include "hako/header.hpp"

namespace hako {

inline constexpr Magic archive_magic{'H', 'A', 'K', 'O', 'A', 'R', 'C', '\0'};
inline constexpr std::uint32_t archive_version = 0; // 0は開発中の形式。第24章で1として固定する

struct ArchiveHeader {
    Magic magic;
    std::uint32_t version;
    std::uint32_t entry_count;
    std::uint64_t toc_offset;
    std::uint64_t toc_size;
    Hash128 toc_hash;
    std::uint32_t names_size;
    std::array<std::uint32_t, 2> reserved;
    std::uint32_t header_crc;
};
static_assert(SealedHeader<ArchiveHeader>);
static_assert(sizeof(ArchiveHeader) == 64);
static_assert(offsetof(ArchiveHeader, entry_count) == 12);
static_assert(offsetof(ArchiveHeader, toc_offset) == 16);
static_assert(offsetof(ArchiveHeader, toc_size) == 24);
static_assert(offsetof(ArchiveHeader, toc_hash) == 32);
static_assert(offsetof(ArchiveHeader, names_size) == 48);

struct EntryRecord {
    std::uint64_t path_hash;
    std::uint64_t offset; // ファイルの先頭からの位置
    std::uint64_t size;
    std::uint32_t name_offset; // 名前の文字列の中の位置
    std::uint32_t name_length;
};
static_assert(OnDisk<EntryRecord>);
static_assert(sizeof(EntryRecord) == 32);
static_assert(offsetof(EntryRecord, offset) == 8);
static_assert(offsetof(EntryRecord, size) == 16);
static_assert(offsetof(EntryRecord, name_offset) == 24);

} // namespace hako
```

### 段階2：作る

`code/ch16/include/hako/archive_writer.hpp`：

```cpp
#pragma once
// アーカイブを作る。作成ツールとテストで使い、ゲームの実行中には使わない。
#include "hako/archive_format.hpp"
#include "hako/vpath.hpp"

#include <vector>

namespace hako {

// [単一] addを繰り返し、最後にfinishを呼ぶ。
// finishが成功するまで、出力はアーカイブとして開けない
class ArchiveWriter {
public:
    // outの元の内容は消える
    explicit ArchiveWriter(BlockDevice& out) : out_(out) {}

    // dataはこの中で書き終える。呼び出した順に、データが並ぶ
    Status add(const VPath& path, ByteSpan data);

    // 目次とヘッダーを書く。同居できないパスがあればalready_exists
    Status finish();

private:
    struct Item {
        VPath path;
        std::uint64_t offset;
        std::uint64_t size;
    };

    Status append(ByteSpan bytes);

    BlockDevice& out_;
    std::uint64_t position_ = 0; // 次に書く位置
    std::vector<Item> items_;
};

} // namespace hako
```

`add`は、渡されたデータをすぐに書きます。全ファイルをメモリに集める必要はありません。

`code/ch16/src/archive_writer.cpp`：

```cpp
#include "hako/archive_writer.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace hako {

namespace {

// 同じパス、ハッシュの衝突、ファイルと同じ名前のディレクトリがないか
bool can_coexist(std::span<const VPath> paths) {
    if (find_conflict(paths)) {
        return false;
    }
    std::set<std::string_view> files;
    for (const VPath& path : paths) {
        files.insert(path.view());
    }
    for (std::string_view path : files) {
        for (std::size_t slash = path.rfind('/'); slash != path.npos; slash = path.rfind('/')) {
            path = path.substr(0, slash);
            if (files.contains(path)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

Status ArchiveWriter::append(ByteSpan bytes) {
    const std::uint64_t end = position_ + bytes.size();
    if (end > out_.size()) {
        HAKO_TRY(out_.resize(std::max(end, out_.size() * 2))); // 余りはfinishで切り落とす
    }
    HAKO_TRY(out_.write_at(position_, bytes));
    position_ = end;
    return {};
}

Status ArchiveWriter::add(const VPath& path, ByteSpan data) {
    if (path.view().empty()) {
        return fail(Error::invalid_argument);
    }
    if (position_ == 0) {
        HAKO_TRY(out_.resize(0));
        HAKO_TRY(append(bytes_of(ArchiveHeader{}))); // 場所だけ空けておく
    }
    items_.push_back({path, position_, data.size()});
    return append(data);
}

Status ArchiveWriter::finish() {
    std::ranges::sort(items_, {}, &Item::path);
    std::vector<VPath> paths;
    for (const Item& item : items_) {
        paths.push_back(item.path);
    }
    if (!can_coexist(paths)) {
        return fail(Error::already_exists);
    }
    if (position_ == 0) { // 1個もaddしていない
        HAKO_TRY(out_.resize(0));
        HAKO_TRY(append(bytes_of(ArchiveHeader{})));
    }

    std::vector<EntryRecord> entries;
    std::string names;
    for (const Item& item : items_) {
        const std::string_view path = item.path.view();
        entries.push_back({.path_hash = item.path.id().value,
                           .offset = item.offset,
                           .size = item.size,
                           .name_offset = static_cast<std::uint32_t>(names.size()),
                           .name_length = static_cast<std::uint32_t>(path.size())});
        names += path;
    }

    std::vector<std::byte> toc;
    for (const ByteSpan part :
         {std::as_bytes(std::span(entries)), std::as_bytes(std::span(names))}) {
        toc.insert(toc.end(), part.begin(), part.end());
    }

    ArchiveHeader header{};
    header.magic = archive_magic;
    header.version = archive_version;
    header.entry_count = static_cast<std::uint32_t>(entries.size());
    header.toc_offset = position_;
    header.toc_size = toc.size();
    header.toc_hash = hash128(toc);
    header.names_size = static_cast<std::uint32_t>(names.size());
    seal_header(header);

    HAKO_TRY(append(toc));
    HAKO_TRY(out_.resize(position_));
    HAKO_TRY(write_object(out_, 0, header)); // 最後に書く。ここまで来なければ、開けない
    return out_.flush();
}

} // namespace hako
```

`append`は、足りなくなるたびに大きさを2倍にします。1ファイルごとに少しずつ伸ばすと、`resize`の回数がファイルの数だけ増えるためです。`std::vector`の伸ばし方と同じ考え方です。

ヘッダーは、最初に0で場所だけ空けておき、最後に本物を書きます。途中でプログラムが止まると、先頭には0が残ります。`magic`が合わないので、作りかけのファイルをアーカイブとして開いてしまうことはありません。ただし、これはプログラムだけが止まった場合の話です。電源が落ちた場合の備えは第7部で扱います。

`can_coexist`は、第5章の`find_conflict`に加えて、`a`というファイルと`a/b`というファイルが同時にないかも調べます。

### 段階3：マウントする

`code/ch16/include/hako/archive_fs.hpp`：

```cpp
#pragma once
// アーカイブを読むファイルシステム。中身は変わらないので、状態を持たない。
#include "hako/archive_format.hpp"
#include "hako/file_system.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hako {

// [単一] 同時に1つのスレッドからだけ使える
class ArchiveFs : public FileSystem {
public:
    // ヘッダーを確かめ、目次を読む。目次の中身は正しいものとして扱う
    static Result<std::shared_ptr<ArchiveFs>> mount(std::shared_ptr<BlockDevice> device);

    // 目次がヘッダーのハッシュと合うかを確かめる。取り込みの直後など、必要なときだけ呼ぶ
    Status verify_toc() const;

    Result<FileInfo> stat(PathId path) const override;
    Result<Node> open(PathId path) override;
    Result<std::size_t> read(Node node, std::uint64_t offset, MutableByteSpan dst) override;
    void close(Node) override {}
    Status list(const VPath& dir, DirVisitor visit) const override;

private:
    explicit ArchiveFs(std::shared_ptr<BlockDevice> device) : device_(std::move(device)) {}

    const EntryRecord* find(PathId path) const;
    std::string_view name(const EntryRecord& entry) const {
        return std::string_view(names_).substr(entry.name_offset, entry.name_length);
    }

    std::shared_ptr<BlockDevice> device_;
    ArchiveHeader header_{};
    std::vector<EntryRecord> entries_; // パスの順
    std::string names_;
};

} // namespace hako
```

`code/ch16/src/archive_fs.cpp`（抜粋）：

```cpp
Result<std::shared_ptr<ArchiveFs>> ArchiveFs::mount(std::shared_ptr<BlockDevice> device) {
    std::shared_ptr<ArchiveFs> fs(new ArchiveFs(std::move(device)));
    BlockDevice& from = *fs->device_;

    const auto header = read_header<ArchiveHeader>(from, 0, archive_magic, archive_version);
    HAKO_TRY(header);
    fs->header_ = *header;

    std::uint64_t offset = header->toc_offset;
    auto entries = read_array<EntryRecord>(from, offset, header->entry_count);
    HAKO_TRY(entries);
    fs->entries_ = std::move(*entries);
    offset += fs->entries_.size() * sizeof(EntryRecord);

    fs->names_.resize(header->names_size);
    HAKO_TRY(from.read_at(offset, std::as_writable_bytes(std::span(fs->names_))));
    return fs;
}
```

ヘッダー、項目の表、名前の3回の読み込みで終わります。ファイルが何個あっても変わりません。

確かめるのはヘッダーだけです。項目の`offset`がファイルの中に収まっているかなどは調べず、作成ツールを信頼します。出所の分からないアーカイブを読む必要がある場合の備えは、付録Gにまとめました。

目次そのものの破損は、`verify_toc`を呼んだときだけ調べます。

### 段階4：読む

`code/ch16/src/archive_fs.cpp`（抜粋）：

```cpp
Result<Node> ArchiveFs::open(PathId path) {
    const EntryRecord* entry = find(path);
    if (!entry) {
        return fail(Error::not_found);
    }
    // 覚えることがないので、項目の番号をそのまま返す。確保もロックもない
    return Node{static_cast<std::uint32_t>(entry - entries_.data()), 1};
}
```

`open`は、OSのファイルを開きません。アーカイブは開いたままで、項目の番号を返すだけです。

`code/ch16/src/archive_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> ArchiveFs::read(Node node, std::uint64_t offset, MutableByteSpan dst) {
    assert(node.index < entries_.size() && node.generation == 1);
    const EntryRecord& entry = entries_[node.index];
    if (offset >= entry.size) {
        return std::size_t{0};
    }
    const auto count =
        static_cast<std::size_t>(std::min<std::uint64_t>(dst.size(), entry.size - offset));
    HAKO_TRY(device_->read_at(entry.offset + offset, dst.first(count)));
    return count;
}
```

`offset`は、ここで足し算が2回出てきます。`entry.offset`はアーカイブの中でのファイルの位置、引数の`offset`はファイルの中での位置です。呼び出す側の`std::span`へ直接読むので、途中のコピーもありません。

`find`は、今のところ先頭から順に調べます。

`code/ch16/src/archive_fs.cpp`（抜粋）：

```cpp
const EntryRecord* ArchiveFs::find(PathId path) const {
    const auto it = std::ranges::find(entries_, path.value, &EntryRecord::path_hash);
    return it == entries_.end() ? nullptr : &*it;
}
```

明らかに無駄がありますが、まず動くものを作り、第18章で測ってから直します。`list`も同じように全項目を調べます。こちらは第19章で直します。

## テスト

書いて読み戻すほかに、次のことを確かめました。

- ファイルが0個でも、正しいアーカイブになる
- 同居できないパスは断られ、書きかけのファイルは開けない
- マウントの要求は、1個でも1,000個でも3回
- どこが壊れると、どの段階で見つかるか

3つ目のテストです。

`code/ch16/tests/archive_test.cpp`（抜粋）：

```cpp
HAKO_TEST("archive: the number of requests does not depend on the number of files") {
    for (const int count : {1, 1000}) {
        Files files;
        for (int i = 0; i < count; ++i) {
            files.emplace_back(std::format("dir{}/file{}", i % 10, i), std::to_string(i));
        }
        const auto memory = build(files);
        const auto device = std::make_shared<hako::CountingDevice>(*memory);
        const auto fs = ArchiveFs::mount(device).value();
        CHECK_EQ(device->stats.reads, 3u); // ヘッダー、項目、名前
        CHECK_EQ(read(*fs, path(files.back().first).id()), files.back().second);
        CHECK_EQ(device->stats.reads, 4u);
    }
}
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
6 run, 0 failed
```

`archive-demo`の出力は、WindowsとLinuxで一致しました。

## ばらファイルと比べる

第3章と同じファイル群を、`HostDirFs`と`ArchiveFs`から、`Vfs`を通して読みます。

```powershell
.\out\msvc\bench\Release\hako-bench.exe archive-read --rounds 9
```

単位はマイクロ秒です。下段は1ファイル当たりの値です。

| ファイル | 段階 | Windows、ばら | Windows、アーカイブ | 参考：WSL2、ばら | 参考：WSL2、アーカイブ |
|---|---|---:|---:|---:|---:|
| 1 KiB × 1,000 | マウント | 2,606 | 168 | 1,729 | 17 |
| | 開く、読む、閉じる | 27.4 | 1.7 | 1.5 | 0.6 |
| 16 KiB × 1,000 | マウント | 2,629 | 197 | 2,039 | 41 |
| | 開く、読む、閉じる | 33.0 | 10.3 | 3.7 | 2.6 |
| 1 MiB × 64 | マウント | 333 | 188 | 190 | 45 |
| | 開く、読む、閉じる | 476 | 559 | 108 | 100 |

この環境での結果です。測定条件は第3章と同じで、ページキャッシュに載った状態、9周の中央値です。

Windowsの1 KiBでは約16倍の差がつきました。開く費用が消えた効果です。16 KiBでは約3倍に縮まります。

**1 MiBでは、アーカイブのほうが遅くなりました。** 開く費用は1 MiBを読む時間に埋もれます。残る差の原因は、まだ突き止めていません。第52章で、OS別の実装も加えて調べ直します。大きなファイルばかりのゲームなら、まとめるだけでは速くならないことを覚えておいてください。

## 設計を振り返る

**目次を先頭に置く設計もあります。** 作る前に全ファイルの名前とサイズが分かっていれば、目次の大きさを先に計算できます。ヘッダーと目次を1回の要求で読めるので、要求1回の費用が大きいネットワーク越しの読み込みなどでは、先頭のほうが有利です。

**ZIP形式を使う方法もあります。** 広く使われ、既存のツールで中身を確かめられます。目次に当たる部分は項目ごとに長さが違うので、解析が必要です。ファイルが数百個で、作成ツールを自分で書きたくないなら、よい選択です。

残っている制約です。

- ツールがなく、C++のコードを書かないとアーカイブを作れない（第17章）
- 検索が項目の数に比例する（第18章）
- 一覧も項目の数に比例する（第19章）
- 圧縮していない（第21〜23章）

## 演習

1. **確認**：`archive-demo`の出力から、`d/b.txt`の項目を探し、`offset`、`size`、`name_offset`、`name_length`を読み取ってください。
2. **改造**：マウントのとき、項目の表と名前を1回の要求で読むように変えられます。目次全体を読んでから分ける方法を試し、要求の回数とコピーの量がどう変わるか調べてください。
3. **設計**：ファイルの中身の直前に、そのファイルのサイズと名前を書く形式を考えます。目次は要らなくなりますか。1個のファイルを探すには、何回読む必要がありますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [PKWARE：ZIP File Format Specification](https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT)（目次を末尾に置く形式の代表例）
