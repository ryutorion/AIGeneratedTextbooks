# 第14章　ハッシュの使い分けと、ヘッダーだけの確認

## この章で作るもの

前章で、どの環境でも同じバイト列になるハイスコア表ができました。しかし、そのバイト列が途中で壊れていても、読む側は気づけません。

この章では、壊れたことを見つける仕組みを加えます。使うのはハッシュです。第5章で作ったXXH64のほかに2種類を用意し、目的によって使い分けます。そして、大きなファイルでも一瞬で確認が終わるように、確かめる範囲を選びます。

## 問題：1ビット違っても、そのまま読めてしまう

前章の`read_object`は、どんなバイト列でも受け取ります。記録の個数が2から3に変わっていれば、3人目としてファイルの外を読もうとします。得点の1ビットが変わっていれば、違う得点が表示されます。

ハイスコア表のファイルは、別の種類のファイルと取り違えられることも、古い版のプログラムが作ったものであることもあります。前章で`magic`と`version`を書いておきましたが、まだ誰も見ていません。

## 考え方1：ハッシュを、目的で選ぶ

ハッシュは、長いデータから短い数値を計算するものでした。何のために使うかによって、必要な性質が違います。

| 目的 | 問いかけ | 使うもの | 長さ |
|---|---|---|---:|
| 破損の検出 | このデータは、書いたときのままか | CRC32C | 32ビット |
| パスの検索 | この名前のファイルは、どこにあるか | XXH64 | 64ビット |
| 同一性の判定 | この2つのデータは、同じ中身か | MurmurHash3（128ビット） | 128ビット |

### 破損の検出

**CRC（cyclic redundancy check、巡回冗長検査）**は、通信や記憶装置で、偶然の誤りを見つけるために使われてきた計算です。**チェックサム（checksum）**と呼ばれる、確認用の数値の一種です。

32ビットなので、でたらめに壊れたデータを見逃す確率は、約43億分の1です。それに加えて、CRCには数学的な保証があります。32ビットの長さに収まるひと続きの誤りなら、確率ではなく**必ず**見つかります。

### 同一性の判定

パッチや重複排除では、「中身が同じなら、1つで済ませる」という判断をします。間違えて違うデータを同じと見なすと、ファイルが別の中身に化けます。しかも、比べる相手は1個ではなく、手元にある全部です。

*n*個のデータの中で、どこかの2個が偶然一致する確率は、*b*ビットのハッシュなら、およそ *n*² ÷ 2^(*b*+1) です。

| データの個数 | 32ビット | 64ビット | 128ビット |
|---:|---:|---:|---:|
| 10万 | ほぼ確実に起こる | 37億分の1 | 7×10²⁸分の1 |
| 10億 | ほぼ確実に起こる | 約3% | 7×10²⁰分の1 |

128ビットあれば、衝突は起こらないものとして扱えます。64ビットでは、個数が増えると心配が残ります。パスの検索で64ビットを使えるのは、第5章で見たとおり、作成ツールが全部の名前を先に調べられるからです。

### どれも、改ざんの検出には使えない

3つとも、誰かが**わざと**データを書き換えた場合には役に立ちません。書き換えた後で、つじつまの合うハッシュを計算し直せるからです。改ざんへの対策は、付録Gで扱います。

## 考え方2：全部ではなく、ヘッダーだけを確かめる

ファイル全体のハッシュを計算すれば、どこが壊れても見つかります。しかし、数十GBのアーカイブで起動のたびに全体を読むわけにはいきません。

そこで、確かめる範囲を2段階に分けます。

```mermaid
flowchart TB
    H["ヘッダー（48バイト）<br/>magic、version、個数、<br/>記録のハッシュ、header_crc"] -->|"header_crcが守る"| H
    H -->|"records_hashが守る"| R["記録（何バイトでも）"]
```

| 段階 | 何を確かめるか | いつ行うか |
|---|---|---|
| 1 | ヘッダー | 開くたび。データの量によらず一定の時間で終わる |
| 2 | 記録の全体 | 必要なときだけ。取り込みや検査ツールなど |

ヘッダーは、記録のハッシュを持っています。だから、ヘッダーが正しければ、いつでも記録を確かめられます。普段は確かめない、というだけです。

これは「データは自分たちのツールが作った正しいものだ」という、本書の前提に基づく選択です。ダウンロードやコピーが終わったときに一度だけ全体を確かめ、その後は信頼します。

### ヘッダーを調べる順序

順序にも意味があります。

1. **`magic`**：種類が違えば、残りを見ても意味がない
2. **`version`**：版が違えば、残りのメンバーの位置や意味が変わっているかもしれない
3. **`header_crc`**：種類も版も合っているのにCRCが違えば、壊れている

2と3を逆にすると、新しい版のファイルを「壊れている」と報告してしまいます。利用者に必要な案内は「ゲームを更新してください」なのに、「データが壊れています」と表示されることになります。

この順序が成り立つためには、`magic`と`version`の位置が、将来のどの版でも変わらないことが必要です。

## 形式を変える：version 2

ハッシュを入れるために、`ScoreHeader`を48バイトに広げます。前の形式とは読み方が違うので、`version`を2に上げます。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | magic | `HAKOSCO`と0 |
| 8 | u32 | version | 2 |
| 12 | u32 | record_count | 記録の個数 |
| 16 | u64 | saved_at | 保存した時刻 |
| 24 | u64[2] | records_hash | 全記録の128ビットハッシュ |
| 40 | u32 | reserved | 0 |
| 44 | u32 | header_crc | 先頭44バイトのCRC32C |

記録の形式は変わりません。書いた結果です。

```powershell
.\out\msvc\examples\Release\score-table.exe
```

```text
00000000  48 41 4b 4f 53 43 4f 00 02 00 00 00 02 00 00 00  HAKOSCO.........
00000010  00 b9 55 69 00 00 00 00 39 ec de 30 4a 92 c1 c6  ..Ui....9..0J...
00000020  a9 95 03 9c 86 41 0b c3 00 00 00 00 f5 5e ce 6f  .....A.......^.o
00000030  41 4b 49 00 00 00 00 00 00 00 00 00 00 00 00 00  AKI.............
00000040  cd 81 01 00 00 00 00 00 07 00 00 00 a2 d3 02 00  ................
00000050  42 45 4e 00 00 00 00 00 00 00 00 00 00 00 00 00  BEN.............
00000060  00 cb 4c 00 01 00 00 00 09 00 00 00 28 11 03 00  ..L.........(...
BEN 4300000000
```

位置`0x18`から16バイトが記録のハッシュ、`0x2c`からの4バイトがヘッダーのCRCです。

CRCを末尾に置くのは、「それより前の全部」を1回で計算できるからです。自分自身を計算に含めることはできません。

## 実装

`code/ch14`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/crc32c.hpp`、`hash128.hpp` | 2つのハッシュ |
| `include/hako/header.hpp` | どの形式にも使える、ヘッダーの確認 |
| `include/hako/error.hpp`、`src/error.cpp` | 4種類のエラーを追加 |
| `examples/score_table.hpp` | version 2 |
| `examples/header_damage.cpp` | わざと壊す実験 |
| `tests/hash_test.cpp`、`header_test.cpp` | テスト |
| `bench/hash_speed.*` | 速さの測定 |

### 段階1：2つのハッシュ

`code/ch14/include/hako/crc32c.hpp`：

```cpp
#pragma once
// CRC32C。データが偶然壊れたことを見つけるための、32ビットの値。
#include "hako/bytes.hpp"

#include <array>
#include <cstdint>

namespace hako {

namespace detail {

inline constexpr auto crc32c_table = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c >> 1) ^ ((c & 1) != 0 ? 0x82F63B78u : 0u);
        }
        table[i] = c;
    }
    return table;
}();

} // namespace detail

// 続きから計算するときは、前回の結果をcrcに渡す
constexpr std::uint32_t crc32c(ByteSpan bytes, std::uint32_t crc = 0) {
    crc = ~crc;
    for (const std::byte b : bytes) {
        crc = detail::crc32c_table[(crc ^ std::to_integer<std::uint32_t>(b)) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

} // namespace hako
```

1バイトごとに表を引く、基本的な方法です。256個の表は、コンパイル時に計算されます。

`code/ch14/include/hako/hash128.hpp`：

```cpp
#pragma once
// MurmurHash3 x64 128。2つのデータの中身が同じかどうかを、比べずに判断するための128ビットの値。
#include "hako/bytes.hpp"

#include <algorithm>
#include <bit>
#include <compare>
#include <cstdint>
#include <cstring>

namespace hako {

struct Hash128 {
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    friend auto operator<=>(const Hash128&, const Hash128&) = default;
};

inline Hash128 hash128(ByteSpan bytes, std::uint32_t seed = 0) {
    constexpr std::uint64_t c1 = 0x87C37B91114253D5;
    constexpr std::uint64_t c2 = 0x4CF5AD432745937F;
    const auto mix1 = [](std::uint64_t k) { return std::rotl(k * c1, 31) * c2; };
    const auto mix2 = [](std::uint64_t k) { return std::rotl(k * c2, 33) * c1; };
    const auto finish = [](std::uint64_t k) {
        k = (k ^ (k >> 33)) * 0xFF51AFD7ED558CCD;
        k = (k ^ (k >> 33)) * 0xC4CEB9FE1A85EC53;
        return k ^ (k >> 33);
    };
    // 16バイトに満たない分は、0を足して読む
    const auto load = [](ByteSpan part) {
        Hash128 k;
        std::memcpy(&k, part.data(), part.size());
        return k;
    };

    std::uint64_t h1 = seed;
    std::uint64_t h2 = seed;
    ByteSpan rest = bytes;
    for (; rest.size() >= 16; rest = rest.subspan(16)) {
        const Hash128 k = load(rest.first(16));
        h1 = (std::rotl(h1 ^ mix1(k.low), 27) + h2) * 5 + 0x52DCE729;
        h2 = (std::rotl(h2 ^ mix2(k.high), 31) + h1) * 5 + 0x38495AB5;
    }
    if (!rest.empty()) {
        const Hash128 k = load(rest);
        h1 ^= mix1(k.low);
        h2 ^= mix2(k.high);
    }
    h1 ^= bytes.size();
    h2 ^= bytes.size();
    h1 += h2;
    h2 += h1;
    h1 = finish(h1);
    h2 = finish(h2);
    h1 += h2;
    h2 += h1;
    return {h1, h2};
}

} // namespace hako
```

MurmurHash3を選んだ理由は、短く書けて、答え合わせの方法が公開されているからです。もっと速いXXH3という方式もありますが、実装がずっと長くなります。

### 段階2：ヘッダーを確かめる

`code/ch14/include/hako/header.hpp`：

```cpp
#pragma once
// どの形式にも共通のヘッダーの扱い。
// 先頭にmagicとversion、末尾の4バイトに、それより前のCRC32Cを置く。
#include "hako/crc32c.hpp"
#include "hako/layout.hpp"

#include <array>
#include <concepts>
#include <cstddef>

namespace hako {

using Magic = std::array<char, 8>;

template <class H>
concept SealedHeader =
    OnDisk<H> && std::same_as<decltype(H::magic), Magic> &&
    std::same_as<decltype(H::version), std::uint32_t> &&
    std::same_as<decltype(H::header_crc), std::uint32_t> && offsetof(H, magic) == 0 &&
    offsetof(H, version) == 8 && offsetof(H, header_crc) == sizeof(H) - 4;

template <SealedHeader H>
std::uint32_t header_crc_of(const H& header) {
    return crc32c(bytes_of(header).first(offsetof(H, header_crc)));
}

template <SealedHeader H>
void seal_header(H& header) {
    header.header_crc = header_crc_of(header);
}

// 種類、版、破損の順に調べる。版が違えば、ヘッダーの残りの意味も違うかもしれない
template <SealedHeader H>
Status check_header(const H& header, const Magic& magic, std::uint32_t version) {
    if (header.magic != magic) {
        return fail(Error::bad_magic);
    }
    if (header.version != version) {
        return fail(Error::bad_version);
    }
    if (header.header_crc != header_crc_of(header)) {
        return fail(Error::bad_header);
    }
    return {};
}

template <SealedHeader H>
Result<H> read_header(BlockDevice& device, std::uint64_t offset, const Magic& magic,
                      std::uint32_t version) {
    auto header = read_object<H>(device, offset);
    HAKO_TRY(header);
    HAKO_TRY(check_header(*header, magic, version));
    return header;
}

} // namespace hako
```

ハイスコア表だけでなく、アーカイブ、パッチの一覧、セーブデータでも同じ約束を使います。そこで、`SealedHeader`というコンセプトにまとめました。メンバーの名前、型、位置が約束に合わない構造体を渡すと、コンパイルエラーになります。

エラーの種類も増やします。

`code/ch14/include/hako/error.hpp`（抜粋）：

```cpp
enum class Error : std::uint8_t {
    not_found,        // その名前のものがない
    bad_magic,        // 別の種類のファイル
    bad_version,      // 知らない版の形式
    bad_header,       // ヘッダーが壊れている
    corrupt,          // データが壊れている
    io,               // OSが読み書きに失敗した
    end_of_file,      // 求めた長さに届かず終わった
    invalid_argument, // 呼び出し方が誤っている
    stale_handle,     // 閉じた後のハンドルを使った
    no_space,         // 書き込む場所が足りない
    already_exists,   // 同じ名前のものがあり、同居できない
    deleted,          // この層で削除の印が付いている。Vfsの外には出ない
};
```

### 段階3：ハイスコア表に組み込む

`code/ch14/examples/score_table.hpp`：

```cpp
#pragma once
// ハイスコア表の形式。ヘッダー1個の後ろに、記録が並ぶ。
#include "hako/hash128.hpp"
#include "hako/header.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

struct ScoreHeader {
    std::array<char, 8> magic;
    std::uint32_t version;
    std::uint32_t record_count;
    std::uint64_t saved_at;     // 1970年からの秒数
    hako::Hash128 records_hash; // 全記録のハッシュ。確かめるかどうかは読む側が決める
    std::uint32_t reserved;     // 0を書く
    std::uint32_t header_crc;   // 先頭44バイトのCRC32C
};
static_assert(hako::SealedHeader<ScoreHeader>);
static_assert(sizeof(ScoreHeader) == 48);
static_assert(offsetof(ScoreHeader, version) == 8);
static_assert(offsetof(ScoreHeader, record_count) == 12);
static_assert(offsetof(ScoreHeader, saved_at) == 16);
static_assert(offsetof(ScoreHeader, records_hash) == 24);
static_assert(offsetof(ScoreHeader, reserved) == 40);
static_assert(offsetof(ScoreHeader, header_crc) == 44);

struct ScoreRecord {
    std::array<char, 16> name; // UTF-8。余りは0で埋める
    std::uint64_t score;
    std::uint32_t stage;
    std::uint32_t clear_ms;
};
static_assert(hako::OnDisk<ScoreRecord>);
static_assert(sizeof(ScoreRecord) == 32);
static_assert(offsetof(ScoreRecord, score) == 16);
static_assert(offsetof(ScoreRecord, stage) == 24);
static_assert(offsetof(ScoreRecord, clear_ms) == 28);

inline constexpr std::array<char, 8> score_magic{'H', 'A', 'K', 'O', 'S', 'C', 'O', '\0'};
inline constexpr std::uint32_t score_version = 2; // 1にはハッシュがなかった

// 長すぎる名前は切る。UTF-8の文字の途中で切れることがある
constexpr std::array<char, 16> fixed_name(std::string_view text) {
    std::array<char, 16> result{};
    for (std::size_t i = 0; i < result.size() && i < text.size(); ++i) {
        result[i] = text[i];
    }
    return result;
}

inline hako::Status write_scores(hako::BlockDevice& device) {
    const ScoreRecord records[] = {
        {.name = fixed_name("AKI"), .score = 98'765, .stage = 7, .clear_ms = 185'250},
        {.name = fixed_name("BEN"), .score = 4'300'000'000, .stage = 9, .clear_ms = 201'000},
    };
    const hako::ByteSpan bytes = std::as_bytes(std::span(records));
    ScoreHeader header{};
    header.magic = score_magic;
    header.version = score_version;
    header.record_count = 2;
    header.saved_at = 1'767'225'600;
    header.records_hash = hako::hash128(bytes);
    hako::seal_header(header); // ほかの値を全部決めてから、最後に呼ぶ
    HAKO_TRY(device.resize(sizeof header + bytes.size()));
    HAKO_TRY(hako::write_object(device, 0, header));
    return device.write_at(sizeof header, bytes);
}

// ヘッダーだけを確かめる。記録の数によらず、すぐ終わる
inline hako::Result<ScoreHeader> open_scores(hako::BlockDevice& device) {
    return hako::read_header<ScoreHeader>(device, 0, score_magic, score_version);
}

// 記録まで全部確かめる
inline hako::Status verify_scores(hako::BlockDevice& device, const ScoreHeader& header) {
    std::vector<ScoreRecord> records(header.record_count);
    HAKO_TRY(device.read_at(sizeof header, hako::writable_bytes_of(records)));
    if (hako::hash128(std::as_bytes(std::span(records))) != header.records_hash) {
        return hako::fail(hako::Error::corrupt);
    }
    return {};
}
```

`seal_header`は、ほかの値を全部決めてから、最後に呼びます。その後で1つでも変えると、CRCが合わなくなります。

`open_scores`が段階1、`verify_scores`が段階2の確認です。

## わざと壊してみる

`header_damage.cpp`は、ハイスコア表の全ビットを1つずつ反転させ、そのたびに開いてみます。ヘッダーは48バイトで384ビット、記録は64バイトで512ビットあります。

```powershell
.\out\msvc\examples\Release\header-damage.exe
```

```text
one bit flipped in the header:
   288  damaged header
    64  unknown file type
    32  unsupported format version
one bit flipped in the records:
   512  accepted by the header check, found by verify
```

ヘッダーの384ビットは、どれが壊れても見つかりました。記録の512ビットは、ヘッダーだけの確認では1つも見つからず、`verify_scores`ではすべて見つかりました。

後半の結果は、欠陥ではなく設計です。開くときの速さと引き換えに、記録の破損は見ないと決めたのです。大切なのは、何を見ていないのかを知っていることです。

## テスト

ハッシュは、間違って実装しても、もっともらしい数値を返します。必ず、公開されている値と比べます。

`code/ch14/tests/hash_test.cpp`（抜粋）：

```cpp
HAKO_TEST("crc32c matches the published check value") {
    CHECK_EQ(hako::crc32c(bytes("123456789")), 0xE3069283u);
    CHECK_EQ(hako::crc32c({}), 0u);
    CHECK_EQ(hako::crc32c(bytes("6789"), hako::crc32c(bytes("12345"))), 0xE3069283u); // 分けて計算
}
```

`code/ch14/tests/hash_test.cpp`（抜粋）：

```cpp
HAKO_TEST("hash128 matches the verification value of its test suite") {
    // {}, {0}, {0,1}, ... のハッシュを並べ、もう一度ハッシュにする。全部の余りの長さを通る
    std::vector<std::byte> key;
    std::vector<hako::Hash128> hashes;
    for (std::uint32_t i = 0; i < 256; ++i) {
        hashes.push_back(hako::hash128(key, 256 - i));
        key.push_back(static_cast<std::byte>(i));
    }
    const hako::Hash128 all = hako::hash128(std::as_bytes(std::span(hashes)));
    CHECK_EQ(static_cast<std::uint32_t>(all.low), 0x6384BA69u);
}
```

2つ目は、MurmurHash3の作者が公開しているテスト用プログラムSMHasherと同じ方法です。長さ0から255までのデータを使うので、16バイトに満たない余りの処理がすべて確かめられます。

ヘッダーの確認では、間違いの種類を見分けられることを確かめます。

`code/ch14/tests/header_test.cpp`（抜粋）：

```cpp
HAKO_TEST("header: tells apart what is wrong") {
    CHECK(check_after([](ScoreHeader& h) { h.magic[0] = 'X'; }).error() == Error::bad_magic);
    CHECK(check_after([](ScoreHeader& h) { h.version = 3; }).error() == Error::bad_version);
    CHECK(check_after([](ScoreHeader& h) { h.record_count = 3; }).error() == Error::bad_header);
    CHECK(check_after([](ScoreHeader& h) { h.reserved = 1; }).error() == Error::bad_header);
    CHECK(check_after([](ScoreHeader& h) { h.header_crc ^= 1; }).error() == Error::bad_header);
    // 新しい版のヘッダーは、CRCの位置が違うかもしれない。壊れているとは言わない
    CHECK(check_after([](ScoreHeader& h) {
              h.version = 3;
              h.header_crc = 0;
          }).error() == Error::bad_version);
}
```

`tests/layout_test.cpp`の期待するバイト列も、version 2に合わせました。ハッシュの値は、この本のコードとは別に書いたPythonのプログラムで計算しています。

```powershell
.\out\msvc\tests\Release\hako-tests.exe header
```

```text
[ ok ] header: a valid header is accepted
[ ok ] header: tells apart what is wrong
[ ok ] header: a truncated file and an empty file are rejected
[ ok ] header: damage in the records is found only by verify
4 run, 0 failed
```

## 費用を測る

```powershell
.\out\msvc\bench\Release\hako-bench.exe hash-speed
```

| データ | ハッシュ | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---|---:|---:|
| 128バイト | CRC32C | 0.14 µs | 0.18 µs |
| 128バイト | XXH64 | 0.009 µs | 0.009 µs |
| 128バイト | hash128 | 0.015 µs | 0.012 µs |
| 64 KiB | CRC32C | 93 µs | 108 µs |
| 64 KiB | XXH64 | 3.3 µs | 3.3 µs |
| 64 KiB | hash128 | 7.0 µs | 6.8 µs |

環境は第3章と同じです。15回の中央値を示しました。

Windowsの結果を1秒当たりに直すと、CRC32Cは約0.7 GB、XXH64は約20 GB、hash128は約9 GBです。ここで作ったCRC32Cは、飛び抜けて遅いことが分かります。1バイトずつ、前の結果を待って計算するためです。

それでも、この実装のまま進みます。ヘッダーの確認なら0.14マイクロ秒で、ファイルを開く費用に比べれば無視できます。データ本体のCRCは、第24章の検査ツールで使うだけで、ゲームの読み込みでは計算しません。x64やArmのCPUには専用の命令がありますが、使うにはコンパイラごとに違う書き方が必要です。

## 設計を振り返る

**XXH64の下32ビットを破損の検出に使う方法もあります。** 速さだけなら、そのほうがずっと有利です。でたらめな破損を見逃す確率も同じです。CRC32Cを選ぶのは、短いひと続きの誤りを必ず見つける保証があるためです。大量のデータを毎回確かめる設計なら、XXH64のほうが勝ちます。

**開くたびに全体を確かめる設計もあります。** セーブデータのように小さくて大切なデータなら、そうすべきです。本書でも、第46章のジャーナルは、読むたびに全体のチェックサムを確かめます。

残っている制約です。

- 見つけることはできても、直すことはできません。直すには、元のデータの写しか、余分な情報が必要です
- 新しい版のファイルを、古いプログラムは一切読めません。互換性の保ち方は第24章で扱います

## 演習

1. **確認**：`version`が3で、`header_crc`も合わないヘッダーを受け取りました。`check_header`は何を返しますか。その理由も説明してください。
2. **改造**：CRC32Cを速くします。表を4個に増やし、4バイトずつまとめて処理する`crc32c_by4`を書いてください。結果が元の関数と同じことを、いろいろな長さで確かめてください。
3. **設計**：100 GBのアーカイブをダウンロードしました。全体を1個のハッシュで確かめる方法と、1 MiBごとのハッシュの一覧で確かめる方法を比べてください。途中の1か所が壊れていたとき、何が違いますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [RFC 3720（iSCSI）](https://www.rfc-editor.org/rfc/rfc3720)（CRC32Cの採用例と検査値）
- [SMHasher](https://github.com/aappleby/smhasher)（MurmurHash3の実装と検証プログラム）
- [xxHashの仕様](https://github.com/Cyan4973/xxHash/blob/dev/doc/xxhash_spec.md)
