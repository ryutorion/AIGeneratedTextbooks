# 第12章　StdFileDeviceと、標準C++でできないこと

## この章で作るもの

前章の`BlockDevice`には、メモリ上の実装しかありません。プログラムを終了すると、書いた内容は消えます。

この章では、ホストのファイルを保存先にする`StdFileDevice`を、標準C++だけで作ります。そして、標準C++では約束できないことを確かめ、それを隠さずに伝える仕組みを加えます。

## 問題：「書いた」とは、どこまで届いたことか

セーブデータを書き込みました。関数は成功を返しました。直後に電源が落ちたら、データは残っているでしょうか。

まず、もっと手前の段階を確かめます。`code/ch12/examples/std_limits.cpp`は、ファイルに`level 7`と書き、直後に別の入口から同じファイルを読みます。

```powershell
.\out\msvc\examples\Release\std-limits.exe
```

```text
after write : ""
after flush : "level 7"
wanted AAAA, got BBBB
```

1行目では、書いたはずの内容が見えません。`flush`を呼んだ後の2行目で、初めて見えました。

3行目は別の問題です。2つの処理が1個の`std::ifstream`を共有し、片方が位置を合わせてから読むまでの間に、もう片方が位置を変えました。`AAAA`を読むはずが、`BBBB`を読んでいます。このプログラムでは順番を固定して再現しましたが、複数のスレッドから使えば、いつ起きるか分からない不具合になります。

## 考え方1：データが通る4つの場所

書いたデータは、一度に保存されるわけではありません。

```mermaid
flowchart LR
    A["1. プログラムの中の<br/>バッファ"] -->|"flush()"| B["2. OSの<br/>ページキャッシュ"]
    B -->|"OSの判断、または<br/>OS専用の命令"| C["3. ドライブの中の<br/>キャッシュ"]
    C -->|"ドライブの判断、または<br/>OS専用の命令"| D["4. 電源が落ちても<br/>残る場所"]
```

どこまで届いていれば、どんな事故に耐えられるかをまとめます。

| 届いた場所 | プログラムが落ちた | OSが止まった、電源が落ちた |
|---|---|---|
| 1. プログラムの中 | 消える | 消える |
| 2. ページキャッシュ | 残る | 消えることがある |
| 3. ドライブのキャッシュ | 残る | 電源が落ちると、消えることがある |
| 4. 残る場所 | 残る | 残る |

途中で止めておくのは、速さのためです。小さな書き込みを溜めてまとめて送れば、回数が減ります。

標準C++の`flush`が行うのは、1から2へ移すところまでです。**2から先へ進める手段は、標準C++にはありません。** WindowsにもLinuxにもmacOSにも専用の命令がありますが、どれもOSごとのAPIです。

`std::ofstream`を閉じても同じです。閉じるときに行われるのも、1から2への移動です。

## 考え方2：位置の指定と読み込みは、1つの操作ではない

`std::fstream`は、「今の位置」を1つだけ持っています。好きな位置から読むには、`seekg`で位置を合わせてから`read`で読みます。2つの操作の間に割り込まれると、冒頭の3行目のことが起こります。

ロックで守れば、間違いは防げます。しかし、その場合は1つずつしか読めません。SSDは、多数の読み込みを同時に受け取ると速くなるように作られています。その性能を引き出すには、位置を引数で渡して1回で読む、OSの命令が必要です。これも標準C++にはありません。

## 考え方3：できないことを、値で伝える

標準C++の限界は、2つあると分かりました。

- `flush`が成功しても、電源が落ちたときに残るとは限らない
- 複数のスレッドから同時に読めない

コメントに書いておくだけでは、読み飛ばされます。そこで、保存先が自分の性質を答えられるようにします。

`code/ch12/include/hako/block_device.hpp`（抜粋）：

```cpp
// 保存先によって違う性質。約束できないことを、値で表す
struct DeviceCaps {
    bool concurrent_read = false; // read_atを、複数のスレッドから同時に呼べる
    bool durable_flush = false;   // flushが成功したら、電源が落ちても内容が残る
};
```

| 保存先 | `concurrent_read` | `durable_flush` |
|---|---|---|
| `MemoryDevice` | true（書き込んでいない間） | false |
| `StdFileDevice` | false | false |
| OS別の実装（第51章） | true | true |

セーブデータのファイルシステムは、`durable_flush`が`false`なら「電源断には耐えられません」と利用者に伝えられます。読み込みを並列にする仕組みは、`concurrent_read`を見て、同時に出す数を決められます。

## 実装

`code/ch12`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/block_device.hpp` | `DeviceCaps`と`caps`を追加 |
| `include/hako/memory_device.hpp`、`counting_device.hpp` | `caps`を実装 |
| `include/hako/std_file_device.hpp`、`src/std_file_device.cpp` | ファイルの保存先 |
| `tests/std_file_device_test.cpp` | テスト |
| `examples/std_limits.cpp`、`bench/device_io.*` | 実験と測定 |

### 段階1：性質を答える

`BlockDevice`に`caps`を加え、`flush`の説明も書き直します。

`code/ch12/include/hako/block_device.hpp`：

```cpp
#pragma once
// 0番から始まるバイト列を、位置を指定して読み書きする保存先。
#include "hako/bytes.hpp"
#include "hako/error.hpp"

#include <cstdint>

namespace hako {

// 保存先によって違う性質。約束できないことを、値で表す
struct DeviceCaps {
    bool concurrent_read = false; // read_atを、複数のスレッドから同時に呼べる
    bool durable_flush = false;   // flushが成功したら、電源が落ちても内容が残る
};

// caps().concurrent_readがtrueのときのread_atを除き、[単一]
class BlockDevice {
public:
    virtual ~BlockDevice() = default;

    // offsetから、dstの長さちょうどを読む。
    // 範囲が末尾を越えていればend_of_file。失敗したとき、dstの内容は決まらない
    virtual Status read_at(std::uint64_t offset, MutableByteSpan dst) = 0;

    // offsetから、srcの全部を書く。サイズは変えない。範囲が末尾を越えていれば、書かずにno_space
    virtual Status write_at(std::uint64_t offset, ByteSpan src) = 0;

    // これまでに書いた内容を、保存先に渡し終える。
    // 電源が落ちても残るのは、caps().durable_flushがtrueのときだけ
    virtual Status flush() = 0;

    virtual std::uint64_t size() const = 0;

    // 大きくしたとき、増えた部分は0になる
    virtual Status resize(std::uint64_t size) = 0;

    virtual DeviceCaps caps() const = 0;
};

} // namespace hako
```

`MemoryDevice`は、読むだけなら何も変更しないので、同時に読めます。

`code/ch12/include/hako/memory_device.hpp`（抜粋）：

```cpp
    DeviceCaps caps() const override { return {.concurrent_read = true}; }
```

`CountingDevice`は、読むたびに数を増やすので、同時には読めません。永続化については、包んでいる相手と同じです。

`code/ch12/include/hako/counting_device.hpp`（抜粋）：

```cpp
    DeviceCaps caps() const override {
        return {.concurrent_read = false, // 数える変数を守っていない
                .durable_flush = inner_.caps().durable_flush};
    }
```

### 段階2：開く

`code/ch12/include/hako/std_file_device.hpp`：

```cpp
#pragma once
#include "hako/block_device.hpp"

#include <filesystem>
#include <fstream>
#include <memory>

namespace hako {

enum class OpenMode : std::uint8_t {
    read_only,  // 既存のファイルを読む
    read_write, // 既存のファイルを読み書きする
    create,     // 空のファイルを作る。すでにあれば中身を消す
};

// 標準C++だけで、ホストのファイルを保存先にする。[単一]
//
// flushは、書いた内容をOSに渡すところまでしか約束しない。プログラムが落ちても残るが、
// 電源が落ちたときに残るとは限らない。caps()は両方ともfalse
class StdFileDevice : public BlockDevice {
public:
    static Result<std::unique_ptr<StdFileDevice>> open(const std::filesystem::path& path,
                                                       OpenMode mode);

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override;
    Status write_at(std::uint64_t offset, ByteSpan src) override;
    Status flush() override;
    std::uint64_t size() const override { return size_; }
    Status resize(std::uint64_t size) override;
    DeviceCaps caps() const override { return {}; }

private:
    StdFileDevice(std::filesystem::path path, OpenMode mode)
        : path_(std::move(path)), writable_(mode != OpenMode::read_only) {}

    // 1個でも失敗したら、それまでの書き込みがどこまで届いたか分からない
    Status fail_io() {
        broken_ = true;
        return fail(Error::io);
    }

    std::filesystem::path path_; // resizeで使う
    std::fstream file_;
    std::uint64_t size_ = 0;
    bool writable_;
    bool broken_ = false;
};

} // namespace hako
```

`std::fstream`を1個だけ持ち、開いたままにします。第3章の方式Dに当たる使い方です。サイズは開いたときに調べて覚えておき、読み込みのたびにOSへ聞くのを避けます。

`code/ch12/src/std_file_device.cpp`（抜粋）：

```cpp
Result<std::unique_ptr<StdFileDevice>> StdFileDevice::open(const std::filesystem::path& path,
                                                           OpenMode mode) {
    if (mode != OpenMode::create) {
        HAKO_TRY(host_file_size(path)); // fstreamは、開けなかった理由を教えてくれない
    }
    std::error_code ec;
    const std::filesystem::path full = std::filesystem::absolute(path, ec);
    if (ec) {
        return fail(Error::io);
    }
    std::unique_ptr<StdFileDevice> device(new StdFileDevice(full, mode));
    auto flags = std::ios::binary | std::ios::in;
    if (mode != OpenMode::read_only) {
        flags |= std::ios::out;
    }
    if (mode == OpenMode::create) {
        flags |= std::ios::trunc;
    }
    device->file_.open(full, flags);
    if (!device->file_) {
        return fail(Error::io);
    }
    const auto size = host_file_size(full);
    HAKO_TRY(size);
    device->size_ = *size;
    return device;
}
```

`std::ios::in | std::ios::out`で開くと、ファイルがない場合は失敗し、ある場合は中身が残ります。`std::ios::trunc`を足すと、なければ作られ、あれば空になります。セーブデータを開くつもりで空にしてしまう事故を防ぐため、動作の違いを`OpenMode`という名前で分けました。

### 段階3：読み書きする

`code/ch12/src/std_file_device.cpp`（抜粋）：

```cpp
Status StdFileDevice::read_at(std::uint64_t offset, MutableByteSpan dst) {
    if (offset > size_ || dst.size() > size_ - offset) {
        return fail(Error::end_of_file);
    }
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(dst.size()));
    return file_ ? Status() : fail_io();
}
```

`code/ch12/src/std_file_device.cpp`（抜粋）：

```cpp
Status StdFileDevice::write_at(std::uint64_t offset, ByteSpan src) {
    if (!writable_) {
        return fail(Error::invalid_argument);
    }
    if (offset > size_ || src.size() > size_ - offset) {
        return fail(Error::no_space);
    }
    file_.clear();
    file_.seekp(static_cast<std::streamoff>(offset));
    file_.write(reinterpret_cast<const char*>(src.data()),
                static_cast<std::streamsize>(src.size()));
    return file_ ? Status() : fail_io();
}
```

`code/ch12/src/std_file_device.cpp`（抜粋）：

```cpp
Status StdFileDevice::flush() {
    if (!writable_) {
        return {};
    }
    file_.clear();
    file_.flush();
    return file_ && !broken_ ? Status() : fail_io();
}
```

`broken_`に注目してください。`write_at`が成功を返しても、データはまだプログラムの中のバッファにあるかもしれません。ディスクが一杯だと分かるのは、ずっと後の操作でバッファを送り出したときです。そのときの失敗を忘れると、最後の`flush`が成功してしまいます。**一度でも失敗したら、その後の`flush`は必ず失敗させます。**

### 段階4：大きさを変える

`code/ch12/src/std_file_device.cpp`（抜粋）：

```cpp
Status StdFileDevice::resize(std::uint64_t size) {
    if (!writable_) {
        return fail(Error::invalid_argument);
    }
    HAKO_TRY(flush()); // 手元に残っている書き込みを、サイズを変える前に出しておく
    std::error_code ec;
    std::filesystem::resize_file(path_, size, ec);
    if (ec == std::errc::no_space_on_device || ec == std::errc::file_too_large) {
        return fail(Error::no_space);
    }
    if (ec) {
        return fail(Error::io);
    }
    size_ = size;
    return {};
}
```

`std::fstream`には、ファイルの大きさを変える機能がありません。`std::filesystem::resize_file`を使います。こちらは開いているファイルではなく名前で指定するので、名前を覚えておく必要がありました。相対パスのままだと、作業ディレクトリが変わったときに別のファイルを指してしまうため、`open`で絶対パスに直しています。

`std::errc`との比較は、OSごとに違うエラー番号を、標準の種類に読み替えてくれます。これで、OS別のコードを書かずに空き容量の不足を見分けられます。

## テスト

前章で作った共通の検査が、そのまま使えます。

`code/ch12/tests/std_file_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("file device: keeps the contract") {
    const TempFile file("device-contract.bin");
    const auto device = StdFileDevice::open(file.path, OpenMode::create);
    REQUIRE(device);
    check_device_contract(**device);
}
```

ファイルならではの動作も確かめます。

`code/ch12/tests/std_file_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("file device: content survives reopening") {
    const TempFile file("device-reopen.bin");
    {
        const auto device = StdFileDevice::open(file.path, OpenMode::create).value();
        CHECK(device->resize(8).has_value());
        CHECK(write_text(*device, 2, "save").has_value());
        CHECK(device->flush().has_value());
        // 閉じる前でも、別の入口から見える
        CHECK_EQ(hako::read_whole_host_file(file.path)->size(), 8u);
        CHECK_EQ(read_text(*StdFileDevice::open(file.path, OpenMode::read_only).value(), 0, 8),
                 std::string("..save.."));
    }
    const auto again = StdFileDevice::open(file.path, OpenMode::read_write).value();
    CHECK_EQ(again->size(), 8u);
    CHECK(write_text(*again, 2, "S").has_value());
    CHECK_EQ(read_text(*again, 0, 8), std::string("..Save..")); // ほかの部分は消えない

    const auto created = StdFileDevice::open(file.path, OpenMode::create).value();
    CHECK_EQ(created->size(), 0u);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "file device"
```

```text
[ ok ] file device: keeps the contract
[ ok ] file device: content survives reopening
[ ok ] file device: a read-only device refuses changes
[ ok ] file device: reports why it cannot open
[ ok ] file device: does not promise what it cannot do
5 run, 0 failed
```

電源が落ちたときの動作は、ここではテストしていません。できないことを、できたように書かないためです。

### 4 GiBを越える位置

第3章で、`std::fseek`の位置は`long`で、Windowsでは2 GiBまでしか指定できないと書きました。`std::fstream`の位置は、本書の3環境のどれでも64ビットです。実際に4 GiBを越える位置に書いて、読み戻します。約4 GiBの空き容量を使うので、自動テストには入れていません。

```powershell
.\out\msvc\bench\Release\hako-bench.exe large-offset
```

```text
offset 4 GiB + 5: ok
```

WindowsとWSL2で成功しました。macOSでは確かめていません。

## 費用を測る

64 MiBのファイルの、ばらばらの位置を読み書きしました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe device-io
```

| 操作 | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| `MemoryDevice`：16 KiB読む | 0.6 µs | 0.9 µs |
| `StdFileDevice`：16 KiB読む | 9.4 µs | 1.5 µs |
| `StdFileDevice`：4 KiB書く | 3.2 µs | 0.7 µs |
| `StdFileDevice`：4 KiB書いて`flush` | 3.3 µs | 0.6 µs |

環境は第3章と同じで、ページキャッシュに載った状態です。2,000回をまとめて測って割った値の、15回の中央値を示しました。

Windowsの読み込みが遅いのは、第3章で見たのと同じ理由だと考えられます。MSVCの`std::fstream`は、大きな読み込みを約4 KiBずつに分けて行います。

`flush`を付けても、時間はほとんど変わりませんでした。付けない場合も、次の操作で位置を合わせるときに、バッファの内容が送り出されるためだと考えられます。そして、4 KiBを書いて`flush`するのに数マイクロ秒しかかかっていません。ドライブへの保存を待っていれば、普通はもっと長くかかります。電源が落ちても残る書き込みの費用は、第51章で実際に測ります。

## 設計を振り返る

**1個の`std::fstream`を開いたままにする方式は、並行に読めません。** スレッドごとに別の`StdFileDevice`を開けば、標準C++だけでも同時に読めます。開くファイルの数は増えますが、OS別のコードを書けない場合の有力な選択肢です。第34章でもう一度考えます。

**`flush`という名前は誤解を招きます。** `sync`や`commit`のような、強い名前を付ける案もありました。しかし、標準C++の実装では、その名前に見合う約束を守れません。名前で約束する代わりに、`caps`で確かめられるようにしました。

残っている制約です。

- 電源が落ちたときに、データが残る保証がない（第51章）
- 並行に読めない（第51章）
- Windowsで、大きな読み込みが遅い（第51章）

第50章までの仕組みは、すべて`StdFileDevice`で動くように作ります。第51章で保存先だけを差し替え、これらの制約を取り除きます。

## 演習

1. **確認**：`write_at`が成功した直後にプログラムが強制終了されました。データは残りますか。`flush`が成功した後ならどうですか。その直後に電源が落ちた場合はどうですか。
2. **改造**：複数のスレッドから使えるように、別の`BlockDevice`を包み、すべての操作をロックで守る`LockedDevice`を作ってください。`caps().concurrent_read`は、何を返すべきですか。
3. **設計**：セーブ画面に「セーブ中は電源を切らないでください」と表示します。表示を消してよいのは、どの時点ですか。`durable_flush`が`false`の場合はどうしますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::basic_ostream::flush](https://en.cppreference.com/w/cpp/io/basic_ostream/flush)
- [cppreference：std::filesystem::resize_file](https://en.cppreference.com/w/cpp/filesystem/resize_file)
- [POSIX：fsync](https://pubs.opengroup.org/onlinepubs/9799919799/functions/fsync.html)
- [Microsoft Learn：FlushFileBuffers](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers)
