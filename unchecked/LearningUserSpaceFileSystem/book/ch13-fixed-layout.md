# 第13章　3環境で同じになる固定レイアウト

## この章で作るもの

前章で、バイト列をファイルに保存できるようになりました。次に決めるのは、そのバイト列の中身です。

この章では、C++の構造体を、どの環境でも同じバイト列として保存する方法を作ります。題材は、2人分のハイスコア表です。小さな例ですが、第16章のアーカイブの目次も、第7部のセーブデータも、同じ規則で作ります。

## 問題：同じ構造体が、同じバイト列にならない

構造体をそのままファイルに書けば簡単です。次の構造体で試します。

`code/ch13/examples/layout_surprises.cpp`（抜粋）：

```cpp
struct NaiveScore {
    char magic[4];
    bool cleared;
    long score;
    wchar_t grade;
};
```

各メンバーの位置と大きさを、2つの環境で表示しました。

```powershell
.\out\msvc\examples\Release\layout-surprises.exe
```

Windows（MSVC）：

```text
cleared: offset 4
score  : offset 8, 4 bytes
grade  : offset 12, 2 bytes
total  : 16 bytes
```

Linux（WSL2、GCC）：

```text
cleared: offset 4
score  : offset 8, 8 bytes
grade  : offset 16, 4 bytes
total  : 24 bytes
```

全体の大きさが、16バイトと24バイトで違います。Windowsで書いたファイルをLinuxで読むと、`score`には隣のデータが混ざります。エラーは出ません。

原因は2つあります。`long`は、64ビットのWindowsでは4バイト、64ビットのLinuxでは8バイトです。`wchar_t`も、2バイトと4バイトで違います。

3つ目の問題は、この出力には現れません。`cleared`は位置4の1バイトですが、その次のメンバーは位置8から始まります。間の3バイトは、第4章で見たパディングです。値が決まっていないので、同じ内容でも書くたびに違うバイト列になるおそれがあります。

## 考え方：並びを、人間が決める

ディスクに置く構造を**オンディスク構造（on-disk structure）**と呼びます。メモリ上の構造と違い、別の環境や、何年も後の自分のプログラムが読むものです。コンパイラに任せず、1バイト単位で決めます。

本書の規則は6つです。

1. **大きさの決まった整数だけを使う。** `std::uint32_t`や`std::uint64_t`です。`long`、`int`、`wchar_t`、ポインターは使いません
2. **リトルエンディアンに固定する。** 本書が対象とする環境は、すべてこの順です
3. **すき間を作らない。** 必要なら`reserved`という名前のメンバーを置き、0を書きます
4. **8バイトのメンバーは、8の倍数の位置に置く。** 規則3とあわせると、コンパイラがすき間を入れる理由がなくなります
5. **文字列は、決まった長さの配列か、別の場所にまとめて置く**
6. **大きさと位置を、`static_assert`で確かめる**

### ハイスコア表の形式

規則に沿って決めた形式です。ヘッダーの後ろに、記録が続きます。

`ScoreHeader`（32バイト）：

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | magic | `HAKOSCO`と0 |
| 8 | u32 | version | 形式の番号 |
| 12 | u32 | record_count | 記録の個数 |
| 16 | u64 | saved_at | 保存した時刻（1970年からの秒数） |
| 24 | u32[2] | reserved | 0 |

`ScoreRecord`（32バイト）：

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[16] | name | 名前。余りは0 |
| 16 | u64 | score | 得点 |
| 24 | u32 | stage | 到達した面 |
| 28 | u32 | clear_ms | かかった時間（ミリ秒） |

先頭の8文字は**マジック（magic）**と呼ばれ、ファイルの種類を見分けるための目印です。画像ファイルを間違えて渡されたとき、最初の8バイトで気づけます。

実際に2人分を書いた結果を見てみましょう。

```powershell
.\out\msvc\examples\Release\score-table.exe
```

```text
00000000  48 41 4b 4f 53 43 4f 00 01 00 00 00 02 00 00 00  HAKOSCO.........
00000010  00 b9 55 69 00 00 00 00 00 00 00 00 00 00 00 00  ..Ui............
00000020  41 4b 49 00 00 00 00 00 00 00 00 00 00 00 00 00  AKI.............
00000030  cd 81 01 00 00 00 00 00 07 00 00 00 a2 d3 02 00  ................
00000040  42 45 4e 00 00 00 00 00 00 00 00 00 00 00 00 00  BEN.............
00000050  00 cb 4c 00 01 00 00 00 09 00 00 00 28 11 03 00  ..L.........(...
BEN 4300000000
```

位置`0x20`から1人目、`0x40`から2人目です。1人目の得点は98,765点、16進数で`0x181cd`です。位置`0x30`から`cd 81 01`と、下の桁から並んでいます。2人目の得点43億は32ビットに収まらないので、5バイト目に`01`が見えます。

この出力は、WindowsとLinuxで完全に一致しました。

## 実装

`code/ch13`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/layout.hpp` | 構造体を読み書きする関数 |
| `include/hako/hexdump.hpp`、`src/hexdump.cpp` | 16進数での表示 |
| `examples/score_table.hpp`、`score_table.cpp` | ハイスコア表 |
| `examples/layout_surprises.cpp` | 冒頭の実験 |
| `tests/layout_test.cpp` | テスト |

### 段階1：構造体を読み書きする

`code/ch13/include/hako/layout.hpp`：

```cpp
#pragma once
// 構造体を、どの環境でも同じバイト列としてディスクに置く。
#include "hako/block_device.hpp"

#include <bit>
#include <type_traits>

namespace hako {

static_assert(std::endian::native == std::endian::little,
              "on-disk structures are used as they are, so only little-endian CPUs work");

// ディスクに置いてよい構造体。固定幅の整数と、その配列だけで作る。
// longやポインターが混ざっていてもここでは分からないので、
// 構造体ごとにsizeofとoffsetofをstatic_assertで確かめる
template <class T>
concept OnDisk = Pod<T> && std::is_standard_layout_v<T> && std::is_default_constructible_v<T>;

template <OnDisk T>
Status write_object(BlockDevice& device, std::uint64_t offset, const T& value) {
    return device.write_at(offset, bytes_of(value));
}

template <OnDisk T>
Result<T> read_object(BlockDevice& device, std::uint64_t offset) {
    T value{};
    HAKO_TRY(device.read_at(offset, writable_bytes_of(value)));
    return value;
}

} // namespace hako
```

最初の`static_assert`は、ビッグエンディアンの環境でコンパイルを止めます。動いてから壊れたデータを読むより、はるかに見つけやすくなります。

`OnDisk`は、第4章の`Pod`に2つの条件を加えたものです。`std::is_standard_layout_v`は、メンバーが宣言した順に並ぶことなどを保証し、`offsetof`を使えるようにします。

このコンセプトは、パディングのある型と、浮動小数点数を含む型を断ります。`float`の0と-0は等しいのに、バイト列が違うからです。小数を保存したいときは、100倍した整数にするか、`std::bit_cast`で`std::uint32_t`に直して保存します。

一方で、`long`やポインターを含む型は通ってしまいます。その環境の中では、何も問題がないからです。だから、`static_assert`で大きさと位置を確かめる規則6が欠かせません。

### 段階2：形式を構造体で書く

`code/ch13/examples/score_table.hpp`：

```cpp
#pragma once
// ハイスコア表の形式。ヘッダー1個の後ろに、記録が並ぶ。
#include "hako/layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

struct ScoreHeader {
    std::array<char, 8> magic;
    std::uint32_t version;
    std::uint32_t record_count;
    std::uint64_t saved_at;                // 1970年からの秒数
    std::array<std::uint32_t, 2> reserved; // 0を書く
};
static_assert(hako::OnDisk<ScoreHeader>);
static_assert(sizeof(ScoreHeader) == 32);
static_assert(offsetof(ScoreHeader, version) == 8);
static_assert(offsetof(ScoreHeader, record_count) == 12);
static_assert(offsetof(ScoreHeader, saved_at) == 16);
static_assert(offsetof(ScoreHeader, reserved) == 24);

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

// 長すぎる名前は切る。UTF-8の文字の途中で切れることがある
constexpr std::array<char, 16> fixed_name(std::string_view text) {
    std::array<char, 16> result{};
    for (std::size_t i = 0; i < result.size() && i < text.size(); ++i) {
        result[i] = text[i];
    }
    return result;
}

inline hako::Status write_scores(hako::BlockDevice& device) {
    const ScoreHeader header{.magic = score_magic,
                             .version = 1,
                             .record_count = 2,
                             .saved_at = 1'767'225'600,
                             .reserved = {}};
    const ScoreRecord records[] = {
        {.name = fixed_name("AKI"), .score = 98'765, .stage = 7, .clear_ms = 185'250},
        {.name = fixed_name("BEN"), .score = 4'300'000'000, .stage = 9, .clear_ms = 201'000},
    };
    HAKO_TRY(device.resize(sizeof header + sizeof records));
    HAKO_TRY(hako::write_object(device, 0, header));
    for (std::size_t i = 0; i < std::size(records); ++i) {
        HAKO_TRY(hako::write_object(device, sizeof header + i * sizeof(ScoreRecord), records[i]));
    }
    return {};
}
```

`static_assert`が並んで、くどく見えるかもしれません。しかし、これは仕様書の表をコンパイラに確かめさせているのです。誰かがメンバーを1つ足せば、その場でコンパイルエラーになります。古いセーブデータが読めなくなってから気づくことはありません。

`read_object`は、手元に用意した構造体の中へ、直接読み込みます。バイト列を別に読んでから`reinterpret_cast`で構造体と見なす書き方は、第4章で説明したとおり避けます。

### 段階3：中身を見る道具

`code/ch13/src/hexdump.cpp`：

```cpp
#include "hako/hexdump.hpp"

#include <algorithm>
#include <format>

namespace hako {

std::string hexdump(ByteSpan bytes) {
    std::string result;
    for (std::size_t begin = 0; begin < bytes.size(); begin += 16) {
        std::string hex;
        std::string text;
        for (const std::byte b :
             bytes.subspan(begin, std::min<std::size_t>(16, bytes.size() - begin))) {
            const auto value = std::to_integer<unsigned>(b);
            hex += std::format("{:02x} ", value);
            text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : '.';
        }
        result += std::format("{:08x}  {:<48} {}\n", begin, hex, text);
    }
    return result;
}

} // namespace hako
```

形式を作っている間は、何度も使います。第16章のアーカイブや、第49章のセーブデータの並びを確かめるときにも使います。

## テスト

バイト列が変わっていないことを、期待するバイトをすべて書いて確かめます。

`code/ch13/tests/layout_test.cpp`（抜粋）：

```cpp
HAKO_TEST("layout: the score table is the same bytes on every platform") {
    constexpr unsigned char expected[] = {
        0x48, 0x41, 0x4b, 0x4f, 0x53, 0x43, 0x4f, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, //
        0x00, 0xb9, 0x55, 0x69, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, //
        0x41, 0x4b, 0x49, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, //
        0xcd, 0x81, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x07, 0x00, 0x00, 0x00, 0xa2, 0xd3, 0x02, 0x00, //
        0x42, 0x45, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, //
        0x00, 0xcb, 0x4c, 0x00, 0x01, 0x00, 0x00, 0x00,
        0x09, 0x00, 0x00, 0x00, 0x28, 0x11, 0x03, 0x00, //
    };
    hako::MemoryDevice device;
    CHECK(write_scores(device).has_value());
    CHECK(std::ranges::equal(device.bytes(), std::as_bytes(std::span(expected))));
}
```

書いて読み戻すだけのテストでは、この章の問題を見つけられません。書く側と読む側が同じように間違っていれば、成功してしまうからです。**期待するバイト列は、プログラムの出力を写すのではなく、仕様の表から作ります。** 筆者は最初、手計算を間違えてこのテストに失敗しました。計算し直し、正しいのはプログラムの側だと確かめてから、期待値を直しています。

```powershell
.\out\msvc\tests\Release\hako-tests.exe layout
```

```text
[ ok ] layout: the score table is the same bytes on every platform
[ ok ] layout: an object can be read back
[ ok ] layout: hexdump shows the last, short line
3 run, 0 failed
```

## 設計を振り返る

**1項目ずつ書き出す方法もあります。** `write_u32(value)`のような関数で、下の桁から1バイトずつ書く方法です。CPUの並び順に関係なく動き、メモリ上の構造を自由に決められます。ビッグエンディアンの環境も対象にするなら、こちらが勝ちます。本書が構造体をそのまま使うのは、読むときの処理をなくせるからです。その効果は第15章で測ります。

**`#pragma pack`は使いません。** すき間をなくす指示ですが、標準C++の機能ではありません。メンバーが中途半端な位置に置かれ、ポインターを取ったときに問題が起きることもあります。並びを自分で決めれば、必要ありません。

**JSONのような文字の形式にも、良さがあります。** 人間が読めて、項目を足すのも簡単です。数十個の設定項目なら、そちらを選ぶべきです。本書の形式が向くのは、数万個の項目を一瞬で読みたい場合です。

残っている制約です。

- 途中のバイトが壊れていても、気づけません（第14章）
- 記録を1個ずつ読むので、数が増えると遅くなります（第15章）
- `version`を書いていますが、まだ誰も確かめていません（第14章）

## 演習

1. **確認**：次のメンバーを、この順で持つ構造体があります。`u8 kind`、`u64 size`、`u16 flags`、`u32 count`。64ビットの環境で、大きさはいくつになりますか。すき間はどこに何バイトできますか。順序を変え、`reserved`を足して、いちばん小さくしてください。
2. **改造**：`ScoreRecord`に、難易度を表す小数（例えば1.5）を保存したくなりました。`std::bit_cast`を使って`float`と`std::uint32_t`を行き来する関数を書き、`stage`の代わりに保存してください。
3. **設計**：名前を16バイトより長くできるようにしたいとします。配列を64バイトに増やす方法と、名前だけを別の場所にまとめて位置と長さを記録する方法を比べてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：基本の型の大きさ](https://en.cppreference.com/w/cpp/language/types)（環境による`long`の違い）
- [cppreference：offsetof](https://en.cppreference.com/w/cpp/types/offsetof)
