# 第51章　NativeFileDevice

## この章で作るもの

第50章までの仕組みは、すべて標準C++だけで動いています。その代わり、第12章で挙げた3つの制約が残っていました。

- 電源が落ちたときに、データが残る保証がない
- 1つの保存先を、いくつものスレッドから同時に読めない
- Windowsで、大きな読み込みが遅い

OSの機能を直接使う保存先`NativeFileDevice`を作り、この3つを取り除きます。`BlockDevice`を差し替えるだけなので、ほかの部品は変わりません。

## 問題：`flush`は、本当に届いているのか

第46章で、`SaveFs`は1回の確定に`flush`を2回呼ぶようになりました。それなのに、`StdFileDevice`の上では、100バイトのセーブが1ミリ秒もかからずに終わりました。

第12章で確かめたとおり、`std::fstream`の`flush`は、内容をOSに渡すところまでしか行いません。OSは、それをメモリに置いたまま「終わりました」と答えます。ドライブに書かれるのは、しばらく後です。

```mermaid
flowchart LR
    A["プログラムの<br/>バッファ"] -->|"fstreamのflush"| B["OSの<br/>ページキャッシュ"]
    B -->|"OSの永続化の命令"| C["ドライブの中の<br/>キャッシュ"] --> D["記録される場所"]
```

第47章では、2回の`flush`のどちらかが働かないだけで、セーブが壊れることを確かめました。`StdFileDevice`では、停電に対して、2回とも働いていないのと同じです。`SaveFs`の仕組みは正しくても、土台の約束が足りません。

## 考え方

### 位置を渡して読む

`std::fstream`は、「今の位置」を1つだけ持っています。読むには、位置を動かしてから読む、という2つの操作が必要です。2つのスレッドが同時に行うと、互いの位置を動かしてしまいます。

OSには、位置と読み込みを1つの命令で渡す方法があります。

| OS | 命令 |
|---|---|
| Linux、macOS | `pread(fd, 読む先, 長さ, 位置)` |
| Windows | `ReadFile(ファイル, 読む先, 長さ, ..., 位置を入れたOVERLAPPED)` |

共有する「今の位置」がないので、ロックは要りません。

### Windowsのハンドルには、2種類ある

Windowsでファイルを開くと、ふつうは**同期ハンドル**になります。同期ハンドルに対する命令は、OSの中で1つずつ順番に行われます。位置を渡しても、並んでは進みません。

`FILE_FLAG_OVERLAPPED`を付けて開くと、**非同期ハンドル**になります。命令は、終わる前に戻ってくることがあります。本書の`read_at`は終わるまで待つ約束なので、終わったことを知らせるイベントを用意し、それを待ちます。

イベントは、同時に進む要求ごとに別々に必要です。1つのスレッドが同時に待つ要求は1つだけなので、スレッドごとに1つ作って使い回します。

### 永続化の命令

| OS | 命令 | 注意 |
|---|---|---|
| Windows | `FlushFileBuffers` | ファイルの内容と管理情報を書き出す |
| Linux | `fsync` | 新しく作ったファイルは、ディレクトリにも必要 |
| macOS | `fcntl(fd, F_FULLFSYNC)` | `fsync`だけでは、ドライブの中のキャッシュに残る |

Linuxの2つ目の注意は、第43章で自分のファイルシステムを作った後なら、理由が分かります。ファイルの名前は、ファイルの中ではなく、**ディレクトリの中身**です。ファイルの中身だけを書き出しても、ディレクトリの項目が届いていなければ、名前ごと消えてしまいます。

### 一度失敗した永続化は、やり直せない

`fsync`が失敗したとき、もう一度呼ぶと成功することがあります。しかし、それは内容が届いたという意味とは限りません。OSによっては、書き出せなかった内容を、すでに捨てています。

1度でも失敗したら、その保存先は信用しないことにします。`SaveVolume`も、確定に失敗した後は、マウントし直すまで書き込みを断りました。同じ考え方です。

## 実装

`code/ch51`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `platform/include/hako/native_file_device.hpp` | `NativeFileDevice`の宣言。OSのヘッダーは出てこない |
| `platform/windows/native_file_device.cpp` | Windows版 |
| `platform/posix/native_file_device.cpp` | LinuxとmacOS版 |
| `platform/CMakeLists.txt` | `hako-native`ライブラリ |
| `include/hako/install.hpp`、`src/install.cpp` | 使う保存先の種類を選べるようにする |
| `tests/native_file_device_test.cpp`、`bench/native_io.cpp` | テストと測定 |

第2章で決めた約束のとおり、OSのヘッダーを読み込むのは`platform/`の中だけです。`hako`本体は、このライブラリの存在を知りません。`hako-tests`も、OS別の部品なしで全部通ります。

### 段階1：共通の宣言

`code/ch51/platform/include/hako/native_file_device.hpp`（抜粋）：

```cpp
// read_atは[任意]、ほかは[単一]。caps()は両方ともtrue
class NativeFileDevice : public BlockDevice {
public:
    static Result<std::unique_ptr<NativeFileDevice>> open(const std::filesystem::path& path,
                                                          OpenMode mode);
    ~NativeFileDevice() override;
    NativeFileDevice(const NativeFileDevice&) = delete;
    NativeFileDevice& operator=(const NativeFileDevice&) = delete;

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override;
    Status write_at(std::uint64_t offset, ByteSpan src) override;
    // 保存先の装置に届くまで待つ。1度失敗したら、それからは失敗し続ける
    Status flush() override;
    std::uint64_t size() const override { return size_; }
    Status resize(std::uint64_t size) override;
    DeviceCaps caps() const override { return {.concurrent_read = true, .durable_flush = true}; }

private:
    // OSのハンドルか、ファイル記述子。型を書くと、OSのヘッダーが要るので整数で持つ
    NativeFileDevice(std::intptr_t file, OpenMode mode)
        : file_(file), writable_(mode != OpenMode::read_only) {}

    std::intptr_t file_;
    std::uint64_t size_ = 0;
    bool writable_;
    bool broken_ = false;
};
```

Windowsの`HANDLE`も、POSIXのファイル記述子も、`std::intptr_t`に収まります。ヘッダーに`#ifdef`を書かずに済みます。

どちらの版をコンパイルするかは、CMakeが選びます。

`code/ch51/platform/CMakeLists.txt`：

```cmake
# OSの機能を直接使う部品。hako本体は、このライブラリを知らない。
if(WIN32)
  add_library(hako-native STATIC windows/native_file_device.cpp)
else()
  add_library(hako-native STATIC posix/native_file_device.cpp)
endif()
target_include_directories(hako-native PUBLIC include)
target_link_libraries(hako-native PUBLIC hako)
hako_set_options(hako-native)
```

### 段階2：POSIX版

`code/ch51/platform/posix/native_file_device.cpp`（抜粋）：

```cpp
Status NativeFileDevice::read_at(std::uint64_t offset, MutableByteSpan dst) {
    if (offset > size_ || dst.size() > size_ - offset) {
        return fail(Error::end_of_file);
    }
    while (!dst.empty()) {
        const ssize_t done = retry([&] {
            return pread(fd_of(file_), dst.data(), std::min(dst.size(), max_request),
                         static_cast<off_t>(offset));
        });
        if (done <= 0) { // 0なら、開いた後に、ほかのプログラムが縮めた
            return fail(Error::io);
        }
        offset += static_cast<std::uint64_t>(done);
        dst = dst.subspan(static_cast<std::size_t>(done));
    }
    return {};
}
```

`pread`は、頼んだ長さより少なく読んで戻ることがあります。残りを、続きから読みます。`retry`は、合図（シグナル）で中断されたときにやり直す関数です。

`code/ch51/platform/posix/native_file_device.cpp`（抜粋）：

```cpp
bool sync_to_disk(int fd) {
#ifdef __APPLE__
    // macOSのfsyncは、装置の中のキャッシュまでは書き出さない
    if (retry([&] { return fcntl(fd, F_FULLFSYNC); }) == 0) {
        return true;
    } // 対応していないファイルシステムでは、fsyncで済ませる
#endif
    return retry([&] { return fsync(fd); }) == 0;
}
```

`code/ch51/platform/posix/native_file_device.cpp`（抜粋）：

```cpp
// 新しいファイルの名前は、ディレクトリの中身。そちらも書き出さないと、名前ごと消えることがある
bool sync_directory(const std::filesystem::path& file) {
    const std::filesystem::path dir = file.has_parent_path() ? file.parent_path() : ".";
    const int fd = retry([&] { return ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); });
    if (fd < 0) {
        return false;
    }
    const bool ok = sync_to_disk(fd);
    close(fd);
    return ok;
}
```

### 段階3：Windows版

`code/ch51/platform/windows/native_file_device.cpp`（抜粋）：

```cpp
// 要求の完了を待つためのイベント。スレッドごとに1つ作り、使い回す
HANDLE thread_event() {
    struct Event {
        HANDLE handle = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ~Event() {
            if (handle) {
                CloseHandle(handle);
            }
        }
    };
    thread_local const Event event;
    return event.handle;
}
```

`code/ch51/platform/windows/native_file_device.cpp`（抜粋）：

```cpp
// 位置を指定して、1回だけ読み書きする。動いたバイト数を返す
template <class Call>
Result<std::size_t> transfer(HANDLE file, std::uint64_t offset, Call call) {
    OVERLAPPED request{};
    request.Offset = static_cast<DWORD>(offset);
    request.OffsetHigh = static_cast<DWORD>(offset >> 32);
    request.hEvent = thread_event();
    if (!request.hEvent) {
        return fail(Error::io);
    }
    if (!call(&request) && GetLastError() != ERROR_IO_PENDING) {
        return fail(Error::io);
    }
    DWORD done = 0;
    if (!GetOverlappedResult(file, &request, &done, TRUE)) {
        return fail(Error::io);
    }
    return done;
}
```

`ReadFile`と`WriteFile`は、終わる前に戻るとき、`FALSE`と`ERROR_IO_PENDING`を返します。これは失敗ではありません。`GetOverlappedResult`の最後の引数を`TRUE`にすると、終わるまで待ちます。

1回の要求の長さは32ビットです。4 GiBを超える配列を渡されても正しく動くよう、1 GiBずつに分けて繰り返します。

### 段階4：使う保存先を選ぶ

第30章の`Installation`は、中で`StdFileDevice`を開いていました。開く関数を、外から渡せるようにします。

`code/ch51/include/hako/std_file_device.hpp`（抜粋）：

```cpp
// ファイルを保存先として開く関数。どの種類の保存先を使うかを、外から選べるようにする
using OpenDevice = Result<std::unique_ptr<BlockDevice>> (*)(const std::filesystem::path& path,
                                                            OpenMode mode);
```

```text
auto game = hako::Installation::open(dir, hako::open_native_file);
```

`hako-patch`の、インストール先を書き換える命令も、`open_native_file`を使うように変えました。

`SaveFs`は、もともと`BlockDevice`を受け取るので、何も変えません。

## テスト

第11章で作った共通の検査を、そのまま使います。

`code/ch51/tests/native_file_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("native device: keeps the contract") {
    const TempDir dir("native-contract");
    const auto device = NativeFileDevice::open(dir.root / "a.bin", OpenMode::create);
    REQUIRE(device);
    check_device_contract(**device);
}
```

いくつものスレッドから同時に読むテストと、`StdFileDevice`で書いたファイルを読むテストも加えました。

```powershell
.\out\msvc\tests\Release\hako-native-tests.exe
```

```text
[ ok ] native device: keeps the contract
[ ok ] native device: the same file through both devices
[ ok ] native device: reports why it cannot open
[ ok ] native device: many threads read at the same time
[ ok ] native device: saves and installations use it
5 run, 0 failed
```

**停電のテストは、していません。** 本当に確かめるには、書いている最中に電源を切り、それを何度も繰り返す設備が要ります。確かめたのは、`flush`の時間が、装置を待っていると考えられる長さになったことまでです。

## 測定

```powershell
.\out\msvc\bench\Release\hako-bench.exe native-io --rounds 15
```

| request | device | median us | p99 us |
|---|---|---:|---:|
| read 16 KiB | StdFileDevice | 9.1 | 20.3 |
| read 16 KiB | NativeFileDevice | 5.0 | 19.3 |
| read 1024 KiB | StdFileDevice | 548.2 | 653.6 |
| read 1024 KiB | NativeFileDevice | 173.8 | 250.5 |
| write 4 KiB | StdFileDevice | 3.2 | 14.7 |
| write 4 KiB | NativeFileDevice | 3.5 | 17.8 |
| write 4 KiB + flush | StdFileDevice | 3.5 | 17.7 |
| write 4 KiB + flush | NativeFileDevice | 269.0 | 461.0 |

この環境のWindowsでの、15周の結果です。256 MiBのファイルが、ページキャッシュに載った状態です。

**読み込みは、大きいほど差が開きます。** 16 KiBで約1.8倍、1 MiBで約3.2倍速くなりました。第12章で見つけた「Windowsでは、`std::fstream`の大きな読み込みが遅い」という問題は、これでなくなります。

**`flush`には、269マイクロ秒かかりました。** `StdFileDevice`の約77倍です。遅くなったのではありません。これが、ドライブに届くまで待つ、本来の費用です。この値は、ドライブによって大きく変わります。HDDなら、1回に10ミリ秒前後かかることもあります。

### いくつものスレッドで読む

| threads | one StdFileDevice MB/s | StdFilePool MB/s | NativeFileDevice MB/s |
|---:|---:|---:|---:|
| 1 | 1881 | 1877 | 5580 |
| 2 | 1738 | 2630 | 8278 |
| 4 | 1665 | 3860 | 11921 |
| 8 | 1626 | 4963 | 13732 |

64 KiBずつ、ばらばらの位置を読んだときの、1秒あたりの量です。1個の`StdFileDevice`は、ロックで順番に読むので、スレッドを増やしても速くなりません。第34章の`StdFilePool`は、スレッドごとにファイルを開くことで、8個のスレッドで約2.6倍になりました。`NativeFileDevice`は、1回開くだけで、1個のスレッドでも約3倍、8個のスレッドでは、`StdFilePool`の約2.8倍です。

どれも、ページキャッシュからメモリへ写す速さです。ドライブの速さではありません。

### セーブの時間を測り直す

```powershell
.\out\msvc\bench\Release\hako-bench.exe save-cost --rounds 15
```

StdFileDevice

| file size | writes | written KiB | flushes | median us | p99 us |
|---:|---:|---:|---:|---:|---:|
| 100 | 4.0 | 20.1 | 2.0 | 52 | 89 |
| 65536 | 4.0 | 84.0 | 2.0 | 149 | 189 |
| 1048576 | 4.0 | 1044.0 | 2.0 | 1663 | 1826 |

| 10 files | writes | flushes | median us | p99 us |
|---|---:|---:|---:|---:|
| one by one | 40.0 | 20.0 | 337 | 413 |
| one transaction | 13.0 | 2.0 | 241 | 289 |

NativeFileDevice

| file size | writes | written KiB | flushes | median us | p99 us |
|---:|---:|---:|---:|---:|---:|
| 100 | 4.0 | 20.1 | 2.0 | 586 | 1879 |
| 65536 | 4.0 | 84.0 | 2.0 | 704 | 1002 |
| 1048576 | 4.0 | 1044.0 | 2.0 | 2565 | 3050 |

| 10 files | writes | flushes | median us | p99 us |
|---|---:|---:|---:|---:|
| one by one | 40.0 | 20.0 | 5976 | 8927 |
| one transaction | 13.0 | 2.0 | 802 | 1311 |

**まとめて確定する効果が、時間に現れました。** 10個のファイルを1個ずつ確定すると約6.0ミリ秒、1回にまとめると約0.8ミリ秒です。`StdFileDevice`では、337マイクロ秒と241マイクロ秒で、あまり差がありませんでした。`flush`20回分の時間は、1回269マイクロ秒とすると約5.4ミリ秒です。差のほとんどが、待ち時間だと分かります。

60 FPSのゲームでは、1フレームが約16.7ミリ秒です。1回の確定は1ミリ秒前後ですが、上位1%では2ミリ秒近くかかることもあります。メインスレッドで待つには、長すぎます。第54章では、セーブを別のスレッドで行います。

## 設計を振り返る

**標準C++版は、捨てません。** 新しい環境に移すとき、まず`StdFileDevice`で全部を動かし、それからOS別の版を書けます。OS別の版に問題があるときの、比べる相手にもなります。

**OSの命令をもっと使う設計もあります。** 今の`read_at`は、1つのスレッドが1つの要求を待ちます。いくつもの要求をまとめて渡し、まとめて完了を受け取る方法もあります。付録Dで紹介します。

残っている制約です。

- ファイルを大きくしても、Linuxでは場所がまだ確保されないことがある。後で書いたときに、ドライブがいっぱいで失敗しうる
- Windowsで新しいファイルを作ったとき、その名前が停電の後に残るかどうかは、確かめられる資料を見つけられなかった。セーブ用のイメージは、最初に1回だけ作り、その後は作り直さない
- macOSでは、この章のコードをまだ動かしていない

## 演習

1. **確認**：`fsync`でファイルの中身だけを書き出し、ディレクトリは書き出さなかったとします。停電の後に起こりうる結果を、2つ挙げてください。
2. **改造**：Linuxで、`resize`のときに場所を確保してしまう`posix_fallocate`を使ってください。`no_space`を返す場所は、どう変わりますか。
3. **設計**：ゲーム機のOSには、独自のセーブ用APIがあります。それを`BlockDevice`にするのと、`SaveFs`の代わりに使うのと、どちらが向いていますか。何を調べて決めますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Microsoft Learn：Synchronous and Asynchronous I/O](https://learn.microsoft.com/en-us/windows/win32/fileio/synchronous-and-asynchronous-i-o)
- [Microsoft Learn：FlushFileBuffers function](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers)
- [Linux man-pages：fsync(2)](https://man7.org/linux/man-pages/man2/fsync.2.html)
- [Apple：fsync(2)](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/fsync.2.html)
