# 第18章　パスの検索

## この章で作るもの

アーカイブを作って読めるようになりました。しかし、ファイルを開くたびに、目次を先頭から順に調べています。

この章では、項目が何個あっても、ほぼ1回で見つかる検索の表を、アーカイブに加えます。

## 問題：目次が長いほど、開くのが遅くなる

第16章の`find`は、先頭から1個ずつハッシュを比べます。1回の検索にかかる時間を測りました（後の表の「線形」です）。

| 項目の数 | 1回の検索 |
|---:|---:|
| 1,000 | 0.1 µs |
| 10,000 | 1.0 µs |
| 100,000 | 19.7 µs |

10万個のファイルがあるゲームで、1フレームに100個を開けば、検索だけで約2ミリ秒です。

存在しないファイルを探すときは、さらに悪くなります。最後まで見なければ、ないことが分かりません。

## 考え方1：二分探索

項目をハッシュの順に並べておけば、真ん中と比べて半分を捨てることを繰り返せます。10万個でも17回ほどの比較で済みます。

ただし、比べる場所が毎回遠くへ飛びます。CPUの近くにあるキャッシュメモリに載っていない場所を読むと、そのたびに待たされます。

## 考え方2：場所を計算で決める

ハッシュは、でたらめに見える数値です。それなら、ハッシュの一部をそのまま「置き場所」にすれば、探す必要がなくなります。

枠を8個用意し、ハッシュの下の3桁（2進数）で置き場所を決めるとします。

| 項目 | ハッシュ | 下の3桁 | 置き場所 |
|---|---|---:|---:|
| 0番 | `0x17` | 7 | 7 |
| 1番 | `0x27` | 7 | 7が使用中 → 0 |
| 2番 | `0x37` | 7 | 7も0も使用中 → 1 |

同じ場所になったら、空いている枠が見つかるまで、1つずつ後ろへずらします。末尾の次は先頭に戻ります。この方法を**開番地法（open addressing）**と呼びます。

```mermaid
flowchart LR
    q["0x37を探す<br/>始点は7"] --> s7["枠7：0番<br/>0x17、違う"] --> s0["枠0：1番<br/>0x27、違う"] --> s1["枠1：2番<br/>0x37、見つかった"]
```

探すときも同じ順にたどります。空いている枠に当たったら、それより後ろにあるはずがないので、「ない」と分かります。

枠が埋まってくると、ずれが長くなります。枠の数を項目の2倍より多くし、必ず半分以上を空けておきます。枠の数を2のべき乗にすると、下の桁を取り出す計算が、割り算ではなくビットの演算1回で済みます。

### ハッシュが完全に一致したら

これまでの話は、置き場所が重なる場合でした。64ビットのハッシュ全体が、違うパスで一致することもありえます。

第14章の表のとおり、10万個で約37億分の1です。起きたときは、作成ツールが検出してエラーにします。第16章の`ArchiveWriter::finish`から呼んでいる`find_conflict`が、文字列を比べて見つけます。人間がファイルの名前を1つ変えれば解決します。

そのおかげで、**実行時には文字列を一度も比べません。** 存在しないパスのハッシュが、存在するファイルと偶然一致する可能性は残ります。10万個のアーカイブで1回探すとき、その確率は約180兆分の1です。

## 形式を変える

目次の末尾に、枠の配列`slots`を足します。1個はu32で、「項目の番号+1」を入れます。0は空きを表します。

ヘッダーの予約領域を1つ使います。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 48 | u32 | names_size | 名前の部分のサイズ。8の倍数にそろえる |
| 52 | u32 | slot_count | 枠の数。2のべき乗 |
| 56 | u32 | reserved | 0 |

名前の部分は、余りを0で埋めて8の倍数にします。後ろの`slots`が、目次の先頭から見て切りのよい位置に来るので、バイト列を目で追いやすくなります。

`archive-demo`の出力の末尾です。

```text
00000090  64 2f 62 2e 74 78 74 00 00 00 00 00 00 00 00 00  d/b.txt.........
000000a0  00 00 00 00 00 00 00 02 00 00 00 00 00 00 00 00  ................
000000b0  00 00 00 00 00 00 00 01 00 00 00                 ...........
```

名前は`0x8b`から始まって16バイトに広がり、`0x9b`からが枠です。項目は2個なので、枠は8個あります。枠3に2（1番の項目）、枠7に1（0番の項目）が入っています。

`d/b.txt`のハッシュは、項目の表で`13 ec 4d 45 …`と並んでいました。下の桁は`0x13`、その下の3桁は3です。枠3に入ったことと合っています。

## 実装

`code/ch18`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/slot_table.hpp` | 検索の表 |
| `include/hako/archive_format.hpp` | `slot_count`を追加 |
| `src/archive_writer.cpp`、`src/archive_fs.cpp` | 表を書く、読む、使う |
| `tests/slot_table_test.cpp`、`bench/lookup.*` | テストと測定 |

### 段階1：表を作って引く

`code/ch18/include/hako/slot_table.hpp`：

```cpp
#pragma once
// ハッシュ値から番号を引く表。u32の配列1個なので、そのままディスクに置ける。
//
// 値は番号+1で、0は空き。要素の数は2のべき乗。
// ハッシュ値の下の桁が示す場所から始め、空きに当たるまで1つずつ後ろを見る（末尾の次は先頭）
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hako {

// hash_of(i)が、i番目の項目のハッシュ値を返す。同じ値があってはいけない
template <class HashOf>
std::vector<std::uint32_t> make_slots(std::size_t count, HashOf hash_of) {
    std::vector<std::uint32_t> slots(std::bit_ceil(count * 2 + 1)); // 半分以上を空けておく
    const std::size_t mask = slots.size() - 1;
    for (std::size_t i = 0; i < count; ++i) {
        std::size_t at = hash_of(i) & mask;
        while (slots[at] != 0) {
            at = (at + 1) & mask;
        }
        slots[at] = static_cast<std::uint32_t>(i + 1);
    }
    return slots;
}

inline constexpr std::uint32_t no_index = 0xFFFF'FFFF;

// 見つからなければno_index
template <class HashOf>
std::uint32_t find_slot(std::span<const std::uint32_t> slots, std::uint64_t hash, HashOf hash_of) {
    assert(std::has_single_bit(slots.size()));
    const std::size_t mask = slots.size() - 1;
    for (std::size_t at = hash & mask; slots[at] != 0; at = (at + 1) & mask) {
        if (hash_of(slots[at] - 1) == hash) {
            return slots[at] - 1;
        }
    }
    return no_index;
}

} // namespace hako
```

ハッシュ値そのものは、表に入れません。`EntryRecord`にすでにあるからです。`hash_of`という関数を渡してもらい、番号からハッシュ値を取り出します。

空きが必ず1個以上あるので、繰り返しは必ず終わります。壊れた表では終わらないこともありえますが、目次は正しいという前提です。

### 段階2：アーカイブに組み込む

作る側は、項目ができた後で表を作ります。

`code/ch18/src/archive_writer.cpp`（抜粋）：

```cpp
    names.resize((names.size() + 7) / 8 * 8);
    const std::vector<std::uint32_t> slots =
        make_slots(entries.size(), [&](std::size_t i) { return entries[i].path_hash; });
```

読む側は、これまでと同じように`read_array`で読みます。検索は次のとおりです。

`code/ch18/src/archive_fs.cpp`（抜粋）：

```cpp
const EntryRecord* ArchiveFs::find(PathId path) const {
    const std::uint32_t index =
        find_slot(slots_, path.value, [&](std::uint32_t i) { return entries_[i].path_hash; });
    return index == no_index ? nullptr : &entries_[index];
}
```

マウントのときに、表を組み立てる必要はありません。作成ツールが組み立てたものを、読むだけで使えます。第15章の演習3の答えが、これです。

## テスト

始点が重なる場合と、末尾から先頭に戻る場合を、手で計算した結果と比べます。上の表と同じ例です。

`code/ch18/tests/slot_table_test.cpp`（抜粋）：

```cpp
HAKO_TEST("slots: items that start at the same place, and wrap around") {
    // 3個なら枠は8個。下の3桁がすべて7なので、7、0、1番に入る
    const std::vector<std::uint64_t> hashes = {0x17, 0x27, 0x37};
    const auto slots = hako::make_slots(3, [&](std::size_t i) { return hashes[i]; });
    CHECK((slots == std::vector<std::uint32_t>{2, 3, 0, 0, 0, 0, 0, 1}));
    CHECK_EQ(find(hashes, 0x17), 0u);
    CHECK_EQ(find(hashes, 0x37), 2u);
    CHECK_EQ(find(hashes, 0x47), hako::no_index); // 3個とも見てから、空きで終わる
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe slots:
```

```text
[ ok ] slots: every item is found, and nothing else
[ ok ] slots: items that start at the same place, and wrap around
[ ok ] slots: an empty table
3 run, 0 failed
```

`tests/pack_test.cpp`のIDは、形式が変わったので更新しました。

## 4つの方法を比べる

```powershell
.\out\msvc\bench\Release\hako-bench.exe lookup
```

1回の検索の時間です。単位はナノ秒です。

| 項目の数 | 線形 | 二分探索 | `std::unordered_map` | 枠の表 | 枠の表（存在しない） |
|---:|---:|---:|---:|---:|---:|
| 100 | 21 | 23 | 4.4 | 3.4 | 2.1 |
| 1,000 | 113 | 37 | 4.6 | 4.3 | 2.1 |
| 10,000 | 1,036 | 54 | 5.7 | 3.9 | 2.1 |
| 100,000 | 19,704 | 83 | 8.7 | 5.0 | 2.2 |

WindowsのMSVCでの、15回の中央値です。探す項目は4,096個を無作為に選び、繰り返し使いました。同じ表を引き続けるので、CPUのキャッシュが効きやすい、有利な条件です。WSL2のGCCでも、傾向は同じでした。

100個では、線形と二分探索に差がありません。項目が少ないうちは、単純な方法で十分です。

枠の表は、10万個でも5ナノ秒でした。1個見つけるまでに見た枠は、平均1.2〜1.5個です。`std::unordered_map`も速く、差はわずかです。選んだ決め手は検索の速さではなく、**マウントのときに作らなくて済む**ことです。`std::unordered_map`は、起動のたびに10万個を登録しなければなりません。

## 設計を振り返る

**二分探索が勝つ条件もあります。** 余分な表が要らないので、目次が小さくなります。枠の表は、10万項目で1 MiB増えます。範囲を指定した検索もできます。メモリが厳しく、開く回数が少ないなら、二分探索で十分です。

**衝突のない表を作る方法もあります。** 作成ツールが、すべての項目が違う場所に入るハッシュの計算式を探しておく方法です（完全ハッシュ）。必ず1回で見つかり、枠も減らせます。平均1.2〜1.5回という今の結果を考えると、複雑にする価値は小さいと判断しました。

残っている制約です。

- ディレクトリの一覧は、まだ全項目を調べている（第19章）
- アーカイブを複数重ねると、層の数だけ検索する（第26章）

## 演習

1. **確認**：枠が8個の表に、ハッシュが`0x05`、`0x0d`、`0x06`の項目を、この順で入れます。それぞれどの枠に入りますか。`0x15`を探すと、何個の枠を見ますか。
2. **改造**：枠にハッシュの上位の一部も入れておくと、`EntryRecord`を見に行く回数を減らせます。枠を64ビットに広げて試し、`lookup`で比べてください。
3. **設計**：実行時に、見つけた項目の名前と、探しているパスを毎回比べることにしたとします。何が安全になり、何を失いますか。開発中だけ比べる方法も考えてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- Donald E. Knuth, *The Art of Computer Programming, Volume 3: Sorting and Searching*, 6.4節（開番地法と、埋まり具合による探索回数の変化）
