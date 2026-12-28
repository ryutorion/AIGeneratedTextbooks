# 第11章　BlockDeviceの設計とMemoryDevice

## この章で作るもの

第2部では、名前からファイルを見つける仕組みを作りました。しかし、ファイルの中身は、まだホストのファイルとして1個ずつばらばらに置かれています。

第3部では、反対側から組み立てます。目標は、1個の大きなファイルの中に、たくさんのファイルを詰めることです。そのためには、「バイト列の何番目から何バイトを読む」という操作が土台になります。

この章では、その土台となる`BlockDevice`の約束を決め、メモリ上で動く`MemoryDevice`と、読み書きの回数を数える`CountingDevice`を作ります。

## 問題：途中で切れたファイルに気づけない

第1章の`toy_image.cpp`は、`std::ifstream`を直接使って、イメージの一部を読みました。あの読み方には、実は不具合があります。

`stage/01.map`は、イメージの位置10から13バイトを占めます。イメージが16バイト目で切れていたら、どうなるでしょうか。コピーに失敗したファイルや、ダウンロードの途中のファイルでは、実際に起こることです。

```powershell
.\out\msvc\examples\Release\device-demo.exe
```

```text
ifstream    : ####..\0\0\0\0\0\0\0
BlockDevice : unexpected end of file
4 x 4 bytes : 4 reads, 16 bytes
1 x 16 bytes: 1 reads, 16 bytes
```

1行目が、第1章と同じ読み方の結果です。エラーにならず、後ろの7バイトが0になったデータが返りました。`\0`は、値が0のバイトを表しています。2行目は、この章で作る`BlockDevice`を使った結果です。

確認を書き忘れたのが原因なので、書き足せば直ります。しかし、これから作るアーカイブやセーブデータでは、イメージを読む箇所が何十個にもなります。そのすべてで正しく確認するより、**確認を済ませた読み方を1つ作り、全員がそれを使う**ほうが確実です。

もう1つ、困ることがあります。「途中で切れたイメージ」をテストするたびに、ディスクにファイルを作って切り詰めなければなりません。「ディスクが一杯」や「書き込みの途中で電源が落ちた」になると、本物のディスクで再現するのはほとんど無理です。

## 考え方：保存先を、番号の付いたバイトの列と見る

**ブロックデバイス（block device）**は、もともとOSの用語で、ディスクのように、決まった大きさの区画を単位に、好きな位置を読み書きできる装置を指します。本書の`BlockDevice`は、その考え方を借りた部品です。ただし、区画の大きさには縛られず、1バイト単位で読み書きできることにします。

```text
位置   0  1  2  3  4  5  6  7  8  9
     +--+--+--+--+--+--+--+--+--+--+
     | 0| 0| 0| a| b| c| 0| 0| y| z|   size() = 10
     +--+--+--+--+--+--+--+--+--+--+
               └─ write_at(3, "abc")
```

名前も、ディレクトリも、「今の位置」もありません。できるのは5つだけです。

| 操作 | 内容 |
|---|---|
| `read_at(位置, 読み込み先)` | 指定した位置から読む |
| `write_at(位置, データ)` | 指定した位置に書く |
| `flush()` | 書いた内容を保存先に残す |
| `size()` | 全体のバイト数 |
| `resize(サイズ)` | 全体のバイト数を変える |

この上にファイルシステムを作れば、保存先がメモリでも、ファイルでも、わざと故障する偽物でも、同じコードが動きます。

```mermaid
flowchart TB
    FS["この先の章で作るファイルシステム<br/>（アーカイブ、セーブデータ）"] --> B["BlockDevice<br/>（約束だけ）"]
    B --> M["MemoryDevice<br/>この章"]
    B --> C["CountingDevice<br/>この章。別の保存先を包む"]
    B --> F["ファイル<br/>第12章、第51章"]
    B --> X["故障を再現するもの<br/>第45章"]
```

### 足りないときの約束

細かい約束を決めておかないと、保存先ごとに動作が変わってしまいます。サイズが10のとき、境目の動作は次のようにします。

| 操作 | 結果 |
|---|---|
| 位置9から1バイト読む | 成功。最後の1バイト |
| 位置10から0バイト読む | 成功。何も読まない |
| 位置9から2バイト読む | `end_of_file` |
| 位置11から0バイト読む | `end_of_file`。末尾より先は存在しない |
| 位置9に2バイト書く | `no_space`。1バイトも書かない |

**足りない読み込みは失敗にします。** 第6章の`FileSystem::read`は、足りなければ読めた分だけを返しました。役割が違うからです。ゲームコードはファイルの長さを知らずに読むことがあります。一方、`BlockDevice`を使うのは、目次を見て「位置10に13バイトある」と知っているファイルシステムです。足りないなら、それはイメージが切れているという異常です。

**書き込みでサイズは変わりません。** 普通のファイルは、末尾を越えて書くと自動的に伸びます。便利ですが、位置の計算を間違えたときにも、静かに巨大なファイルができてしまいます。大きさを変える操作を`resize`に分けておけば、間違いは`no_space`として現れます。

## 実装

`code/ch11`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/block_device.hpp` | 約束 |
| `include/hako/memory_device.hpp`、`src/memory_device.cpp` | メモリ上の保存先 |
| `include/hako/counting_device.hpp` | 要求を数える保存先 |
| `include/hako/error.hpp`、`src/error.cpp` | `no_space`を追加 |
| `tests/device_contract.hpp`、`tests/memory_device_test.cpp` | テスト |
| `examples/device_demo.cpp` | 冒頭の実験 |

### 段階1：約束を書く

`code/ch11/include/hako/block_device.hpp`：

```cpp
#pragma once
// 0番から始まるバイト列を、位置を指定して読み書きする保存先。
#include "hako/bytes.hpp"
#include "hako/error.hpp"

#include <cstdint>

namespace hako {

// [単一] 同時に1つのスレッドからだけ使える
class BlockDevice {
public:
    virtual ~BlockDevice() = default;

    // offsetから、dstの長さちょうどを読む。
    // 範囲が末尾を越えていればend_of_file。失敗したとき、dstの内容は決まらない
    virtual Status read_at(std::uint64_t offset, MutableByteSpan dst) = 0;

    // offsetから、srcの全部を書く。サイズは変えない。範囲が末尾を越えていれば、書かずにno_space
    virtual Status write_at(std::uint64_t offset, ByteSpan src) = 0;

    // これまでに書いた内容を、保存先に残す。どこまで残るかは保存先による
    virtual Status flush() = 0;

    virtual std::uint64_t size() const = 0;

    // 大きくしたとき、増えた部分は0になる
    virtual Status resize(std::uint64_t size) = 0;
};

} // namespace hako
```

読み込み先は、呼び出し側が用意します。`BlockDevice`がメモリを確保して返すことはありません。目次の配列でも、ゲームが用意したバッファでも、最終的に使う場所へ直接読み込めるようにするためです。

`flush`の説明が「どこまで残るかは保存先による」と歯切れの悪い書き方になっているのは、理由があります。電源が落ちても残ることを、標準C++だけでは約束できないからです。次の章で詳しく扱います。

位置は64ビットの整数です。32ビットでは4 GiBまでしか指せず、今のゲームのアセットには足りません。

### 段階2：MemoryDevice

`code/ch11/include/hako/memory_device.hpp`：

```cpp
#pragma once
#include "hako/block_device.hpp"

#include <vector>

namespace hako {

// メモリ上の保存先。[単一]
class MemoryDevice : public BlockDevice {
public:
    static constexpr std::uint64_t unlimited = ~std::uint64_t{0};

    MemoryDevice() = default;
    // max_sizeを超えて大きくしようとすると、no_spaceになる。空き容量の不足を再現するときに使う
    explicit MemoryDevice(std::vector<std::byte> bytes, std::uint64_t max_size = unlimited)
        : bytes_(std::move(bytes)), max_size_(max_size) {}

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override;
    Status write_at(std::uint64_t offset, ByteSpan src) override;
    Status flush() override { return {}; } // 書いた時点で、もう反映されている
    std::uint64_t size() const override { return bytes_.size(); }
    Status resize(std::uint64_t size) override;

    // 中身をのぞく。resizeするまで有効
    ByteSpan bytes() const { return bytes_; }

private:
    std::vector<std::byte> bytes_;
    std::uint64_t max_size_ = unlimited;
};

} // namespace hako
```

`code/ch11/src/memory_device.cpp`：

```cpp
#include "hako/memory_device.hpp"

#include <algorithm>

namespace hako {

namespace {

// offset + lengthは桁あふれしうるので、引き算で比べる
bool fits(std::uint64_t size, std::uint64_t offset, std::uint64_t length) {
    return offset <= size && length <= size - offset;
}

} // namespace

Status MemoryDevice::read_at(std::uint64_t offset, MutableByteSpan dst) {
    if (!fits(size(), offset, dst.size())) {
        return fail(Error::end_of_file);
    }
    std::ranges::copy(bytes().subspan(static_cast<std::size_t>(offset), dst.size()), dst.begin());
    return {};
}

Status MemoryDevice::write_at(std::uint64_t offset, ByteSpan src) {
    if (!fits(size(), offset, src.size())) {
        return fail(Error::no_space);
    }
    std::ranges::copy(src, bytes_.begin() + static_cast<std::ptrdiff_t>(offset));
    return {};
}

Status MemoryDevice::resize(std::uint64_t size) {
    if (size > max_size_) {
        return fail(Error::no_space);
    }
    bytes_.resize(static_cast<std::size_t>(size));
    return {};
}

} // namespace hako
```

範囲の検査を`offset + length <= size`と書いてはいけません。`offset`が64ビットの最大値に近いと、足し算が一周して小さな数になり、検査を通ってしまいます。`fits`のように引き算で比べれば、桁あふれは起こりません。`offset <= size`を先に確かめてあるので、引き算の結果が負になることもありません。

本書は、読み込みのたびにデータの正しさを検査しない方針です。ここで範囲だけは調べるのは、ファイルが切れていることを知る手段がほかにないためです。費用は整数の比較2回です。

`max_size`は、空き容量の不足を再現するためのものです。本物のディスクを一杯にしなくても、`resize`が失敗する場面をテストできます。

### 段階3：CountingDevice

`code/ch11/include/hako/counting_device.hpp`：

```cpp
#pragma once
#include "hako/block_device.hpp"

namespace hako {

struct DeviceStats {
    std::uint64_t reads = 0;
    std::uint64_t read_bytes = 0;
    std::uint64_t writes = 0;
    std::uint64_t written_bytes = 0;
    std::uint64_t flushes = 0;
};

// 別の保存先にそのまま渡しながら、成功した要求を数える。
// innerは、このオブジェクトより長く生きていなければならない。[単一]
class CountingDevice : public BlockDevice {
public:
    explicit CountingDevice(BlockDevice& inner) : inner_(inner) {}

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override {
        HAKO_TRY(inner_.read_at(offset, dst));
        ++stats.reads;
        stats.read_bytes += dst.size();
        return {};
    }
    Status write_at(std::uint64_t offset, ByteSpan src) override {
        HAKO_TRY(inner_.write_at(offset, src));
        ++stats.writes;
        stats.written_bytes += src.size();
        return {};
    }
    Status flush() override {
        HAKO_TRY(inner_.flush());
        ++stats.flushes;
        return {};
    }
    std::uint64_t size() const override { return inner_.size(); }
    Status resize(std::uint64_t size) override { return inner_.resize(size); }

    DeviceStats stats; // 測り直すときは {} を代入する

private:
    BlockDevice& inner_;
};

} // namespace hako
```

この保存先は、自分ではデータを持ちません。別の`BlockDevice`を包み、数えながらそのまま渡します。約束が同じなので、使う側は包まれていることに気づきません。

冒頭の実験の後半は、同じ16バイトを、4バイトずつ4回で読んだ場合と、1回で読んだ場合です。読んだ量は同じでも、要求の回数は4対1でした。第3章で見たように、小さな読み込みを繰り返すと、回数が時間を左右します。時間は機械によって変わりますが、**回数はどの環境でも同じ**です。これからの章では、仕組みの良し悪しを、時間と回数の両方で比べます。

約束の形が同じ部品を重ねる方法は、第45章で、わざと故障する保存先を作るときにも使います。

## テスト

約束は、`MemoryDevice`だけのものではありません。次の章のファイル版も、第51章のOS別の版も、同じ動作をしなければなりません。そこで、**どの実装にも使える検査**を1つ書きます。

`code/ch11/tests/device_contract.hpp`：

```cpp
#pragma once
// BlockDeviceの約束を、どの実装にも同じように確かめる。
#include "hako/block_device.hpp"
#include "test.hpp"

#include <limits>
#include <string>

inline hako::Status write_text(hako::BlockDevice& device, std::uint64_t offset,
                               std::string_view text) {
    return device.write_at(offset, std::as_bytes(std::span(text)));
}

// 読めたら中身を、読めなければエラーの名前を返す。0のバイトは . で表す
inline std::string read_text(hako::BlockDevice& device, std::uint64_t offset, std::size_t size) {
    std::string text(size, '?');
    const auto status = device.read_at(offset, std::as_writable_bytes(std::span(text)));
    if (!status) {
        return std::string(to_string(status.error()));
    }
    for (char& c : text) {
        c = c == '\0' ? '.' : c;
    }
    return text;
}

// deviceは空の状態で渡す
inline void check_device_contract(hako::BlockDevice& device) {
    using hako::Error;
    constexpr std::uint64_t huge = std::numeric_limits<std::uint64_t>::max();

    // 空
    CHECK_EQ(device.size(), 0u);
    CHECK_EQ(read_text(device, 0, 0), std::string());
    CHECK_EQ(read_text(device, 0, 1), std::string("unexpected end of file"));
    CHECK(write_text(device, 0, "a").error() == Error::no_space); // 書いても伸びない

    // 大きくすると0で埋まり、位置を指定して書ける
    CHECK(device.resize(10).has_value());
    CHECK_EQ(device.size(), 10u);
    CHECK(write_text(device, 3, "abc").has_value());
    CHECK(write_text(device, 8, "yz").has_value());
    CHECK_EQ(read_text(device, 0, 10), std::string("...abc..yz"));
    CHECK_EQ(read_text(device, 4, 1), std::string("b"));

    // 末尾の境界
    CHECK_EQ(read_text(device, 9, 1), std::string("z"));
    CHECK_EQ(read_text(device, 10, 0), std::string());
    CHECK_EQ(read_text(device, 9, 2), std::string("unexpected end of file"));
    CHECK_EQ(read_text(device, 11, 0), std::string("unexpected end of file"));
    CHECK_EQ(read_text(device, huge, 2), std::string("unexpected end of file")); // 足すと桁あふれ

    // 入りきらない書き込みは、入る分も書かない
    CHECK(write_text(device, 9, "12").error() == Error::no_space);
    CHECK(write_text(device, huge, "12").error() == Error::no_space);
    CHECK_EQ(read_text(device, 0, 10), std::string("...abc..yz"));

    // 縮めて切り落とした内容は、伸ばしても戻らない
    CHECK(device.resize(4).has_value());
    CHECK_EQ(read_text(device, 0, 4), std::string("...a"));
    CHECK(device.resize(10).has_value());
    CHECK_EQ(read_text(device, 0, 10), std::string("...a......"));

    CHECK(device.flush().has_value());
}
```

新しい保存先を作ったら、この関数に渡すだけです。メモリ版の検査は、次の数行で済みます。

`code/ch11/tests/memory_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("device: MemoryDevice keeps the contract") {
    hako::MemoryDevice device;
    check_device_contract(device);
}
```

`code/ch11/tests/memory_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("device: CountingDevice keeps the contract, too") {
    hako::MemoryDevice inner;
    hako::CountingDevice device(inner);
    check_device_contract(device);
    CHECK_EQ(device.size(), inner.size());
}
```

空き容量の不足も確かめます。失敗した後に、それまでの内容が残っていることが大切です。

`code/ch11/tests/memory_device_test.cpp`（抜粋）：

```cpp
HAKO_TEST("device: a full device keeps its content") {
    hako::MemoryDevice device(std::vector<std::byte>(4), 6);
    CHECK(write_text(device, 0, "abcd").has_value());
    CHECK(device.resize(6).has_value());
    CHECK(device.resize(7).error() == Error::no_space);
    CHECK_EQ(device.size(), 6u);
    CHECK_EQ(read_text(device, 0, 6), std::string("abcd.."));
}
```

`code/ch11`で、第2章と同じ3つのコマンドを実行してから、追加したテストだけを動かします。

```powershell
.\out\msvc\tests\Release\hako-tests.exe device
```

```text
[ ok ] device: MemoryDevice keeps the contract
[ ok ] device: CountingDevice keeps the contract, too
[ ok ] device: only successful requests are counted
[ ok ] device: a full device keeps its content
4 run, 0 failed
```

## 設計を振り返る

**固定サイズの区画だけを読み書きする設計もあります。** 本物のディスクは、512バイトや4,096バイトの単位で読み書きします。`read_block(番号)`という形にすれば、OSのキャッシュを通さずにディスクを直接扱う場合に合います。本書の保存先は普通のファイルで、単位の調整はOSがしてくれるため、1バイト単位の形を選びました。

**「今の位置」を持つ設計もあります。** `std::fstream`がその形です。先頭から順に読むだけなら、位置を渡さずに済んで簡単です。しかし、目次を見てあちこちを読む使い方では、読む前に必ず位置を合わせることになります。1つの操作にまとめるほうが、合わせ忘れを防げます。複数のスレッドから読む場合にも、共有する「今の位置」がないことが前提になります。

**切り替えには仮想関数を使います。** 理由は第6章の`FileSystem`と同じで、1回の呼び出しが読み込み1回に当たるため、間接呼び出しの費用は埋もれます。`MemoryDevice`から数バイトずつ大量に読む使い方では、割合が大きくなります。その場合は、まとめて読むか、テンプレートで切り替えるほうが勝ちます。

残っている制約です。

- まだ、ディスクに保存する方法がありません（第12章）
- 複数のスレッドから同時には使えません（第51章で、並行に読める実装を作る）

## 演習

1. **確認**：サイズが100の`BlockDevice`で、次の操作の結果はそれぞれどうなりますか。位置100に0バイト書く。位置0から100バイト読む。位置60から41バイト読む。`resize(50)`の後に位置50から0バイト読む。
2. **改造**：書き込みをすべて断る`ReadOnlyDevice`を作ってください。別の`BlockDevice`を包む形にし、読み込みはそのまま通します。書き込めないことを表すエラーには、何を使いますか。
3. **設計**：`read_at`が、読み込み先に写す代わりに、内部のデータを指す`ByteSpan`を返す設計を考えます。どの保存先で得をし、どの保存先で困りますか。返した`ByteSpan`は、いつまで有効だと約束しますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linuxカーネルの文書：Block](https://docs.kernel.org/block/index.html)
- [SQLite：The OS Interface（VFS）](https://sqlite.org/vfs.html)（保存先を差し替えられるようにした、実際の設計の例）
