# 第15章　一括読み込み

## この章で作るもの

前章までで、ヘッダーを一瞬で確かめられるようになりました。残っているのは、その後ろに並ぶたくさんの記録です。

この章では、何万個もの記録を、1回の要求で配列に読み込む関数を作ります。第16章からのアーカイブは、この方法で目次を読みます。

## 問題：1個ずつ読むと、項目の数だけ時間がかかる

第13章の`read_object`を繰り返せば、記録を全部読めます。

`code/ch15/bench/mount_time.cpp`（抜粋）：

```cpp
// 1項目ごとに要求を出す
std::vector<Item> read_one_by_one(hako::BlockDevice& device, std::size_t count) {
    std::vector<Item> result(count);
    for (std::size_t i = 0; i < count; ++i) {
        result[i] = hako::read_object<Item>(device, i * sizeof(Item)).value();
    }
    return result;
}
```

1項目が32バイトなら、1万項目でも約312 KiBです。大きなデータではありません。ところが、測ってみると、Windowsで3.9ミリ秒かかりました。10万項目なら40ミリ秒です。60 fpsのゲームの1フレームは約16.7ミリ秒なので、2フレーム分を超えます。

## 考え方：ディスク上の並びと、メモリ上の並びを同じにする

時間がかかる理由は、データの量ではなく、要求の回数です。`read_object`は、1回ごとに範囲を確かめ、位置を合わせ、ライブラリの中を通ります。

第13章の規則に従って作った構造体は、ディスク上でもメモリ上でも、まったく同じ並びです。それなら、配列全体を1つのバイト列と見なして、1回で読めるはずです。

```mermaid
flowchart LR
    subgraph D["ディスク"]
        D1["記録0"] --- D2["記録1"] --- D3["記録2"] --- D4["…"]
    end
    subgraph M["メモリ：std::vector"]
        M1["記録0"] --- M2["記録1"] --- M3["記録2"] --- M4["…"]
    end
    D ==>|"read_at 1回"| M
```

読み終わった時点で、配列はもう使えます。文字列を数値に直す**解析（parsing）**も、項目ごとの詰め替えも要りません。

1万項目の場合に、要求の回数がどう変わるかを数えると、次のとおりです。

| 読み方 | 要求の回数 | 読むバイト数 |
|---|---:|---:|
| 1個ずつ | 10,000 | 320,000 |
| 一括 | 1 | 320,000 |

読むバイト数は同じです。

## 実装

`code/ch15`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/layout.hpp` | `write_array`と`read_array` |
| `examples/score_table.hpp` | `read_scores` |
| `tests/layout_test.cpp` | テストを追加 |
| `bench/mount_time.*` | 読み方の比較 |

### 段階1：配列を読み書きする

`code/ch15/include/hako/layout.hpp`（抜粋）：

```cpp
// 配列全体を、1回の要求で書く
template <OnDisk T>
Status write_array(BlockDevice& device, std::uint64_t offset, const std::vector<T>& values) {
    return device.write_at(offset, std::as_bytes(std::span(values)));
}
```

`code/ch15/include/hako/layout.hpp`（抜粋）：

```cpp
// count個を、1回の要求で配列に読む。メモリはこの関数が1回だけ確保する。
// countは、確かめたヘッダーから取った値を渡す
template <OnDisk T>
Result<std::vector<T>> read_array(BlockDevice& device, std::uint64_t offset, std::size_t count) {
    std::vector<T> values(count);
    HAKO_TRY(device.read_at(offset, writable_bytes_of(values)));
    return values;
}
```

先に`std::vector`で`count`個の構造体を作り、その場所へ直接読み込みます。`writable_bytes_of`は、第4章で作った、配列をバイトの範囲として見せる関数です。構造体はすでに存在しているので、`reinterpret_cast`でバイト列を構造体と見なす必要はありません。

`count`は、`check_header`で確かめたヘッダーから取ります。壊れた個数をそのまま使うと、とてつもない量のメモリを確保しようとします。前章でヘッダーのCRCを先に確かめたのは、このためでもあります。

### 段階2：ハイスコア表に組み込む

`code/ch15/examples/score_table.hpp`（抜粋）：

```cpp
// 記録を全部、1回の要求で読む
inline hako::Result<std::vector<ScoreRecord>> read_scores(hako::BlockDevice& device,
                                                          const ScoreHeader& header) {
    return hako::read_array<ScoreRecord>(device, sizeof header, header.record_count);
}
```

開くときの流れは、次の2回の要求だけになりました。

1. ヘッダーを読み、種類、版、CRCを確かめる（`open_scores`）
2. ヘッダーに書かれた個数の記録を、まとめて読む（`read_scores`）

記録が2個でも10万個でも、2回です。

## テスト

件数を変えても要求が1回であることを、第11章の`CountingDevice`で確かめます。

`code/ch15/tests/layout_test.cpp`（抜粋）：

```cpp
HAKO_TEST("array: any number of records takes one request") {
    for (const std::size_t count : {std::size_t{1}, std::size_t{2}, std::size_t{10'000}}) {
        std::vector<ScoreRecord> written(count);
        for (std::size_t i = 0; i < count; ++i) {
            written[i].score = i * 1'000'003;
        }
        hako::MemoryDevice memory;
        hako::CountingDevice device(memory);
        CHECK(device.resize(16 + count * sizeof(ScoreRecord)).has_value());
        CHECK(hako::write_array(device, 16, written).has_value());
        const auto read = hako::read_array<ScoreRecord>(device, 16, count);
        REQUIRE(read);
        CHECK_EQ(read->size(), count);
        CHECK_EQ(read->back().score, (count - 1) * 1'000'003);
        CHECK(
            std::ranges::equal(std::as_bytes(std::span(*read)), std::as_bytes(std::span(written))));
        CHECK_EQ(device.stats.reads, 1u);
        CHECK_EQ(device.stats.writes, 1u);
    }
}
```

境界の場合も確かめます。0個の配列と、最後の1バイトが足りないファイルです。

`code/ch15/tests/layout_test.cpp`（抜粋）：

```cpp
HAKO_TEST("array: an empty array and a truncated file") {
    hako::MemoryDevice device(std::vector<std::byte>(3 * sizeof(ScoreRecord) - 1));
    CHECK_EQ(hako::read_array<ScoreRecord>(device, 0, 0)->size(), 0u);
    CHECK_EQ(hako::read_array<ScoreRecord>(device, device.size(), 0)->size(), 0u);
    CHECK_EQ(hako::read_array<ScoreRecord>(device, 0, 2)->size(), 2u);
    CHECK(hako::read_array<ScoreRecord>(device, 0, 3).error() == hako::Error::end_of_file);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe array:
```

```text
[ ok ] array: any number of records takes one request
[ ok ] array: an empty array and a truncated file
[ ok ] array: the score table is read with two requests
3 run, 0 failed
```

「速い」ことは環境によって変わるので、テストには向きません。「要求が1回である」ことは、どの環境でも同じように確かめられます。

## 費用を測る

アーカイブの目次に見立てた、1項目32バイトの表を読みます。5つの方法を比べました。

| 方法 | 内容 |
|---|---|
| テキストを解析 | 数値を文字で書いたファイルを一括で読み、`std::from_chars`で数値に直す |
| 1個ずつ | `read_object`を項目の数だけ呼ぶ |
| 一括して詰め替え | 1回で読み、1バイトずつ組み立てて構造体に入れる |
| `read_array` | この章の方法 |
| 0で埋めない`read_array` | 配列を初期化せずに用意し、1回で読む |

```powershell
.\out\msvc\bench\Release\hako-bench.exe mount-time --rounds 15
```

結果の中央値です。単位はマイクロ秒です。

| 方法 | Windows、1,000項目 | Windows、1万項目 | Windows、10万項目 | 参考：WSL2、10万項目 |
|---|---:|---:|---:|---:|
| テキストを解析 | 85 | 835 | 8,902 | 5,270 |
| 1個ずつ | 395 | 3,950 | 40,436 | 32,451 |
| 一括して詰め替え | 40 | 336 | 3,641 | 1,481 |
| `read_array` | 24 | 200 | 2,508 | 389 |
| 0で埋めない`read_array` | 22 | 181 | 2,324 | 249 |

環境は第3章と同じです。開いたままのファイルを`StdFileDevice`で読み、ページキャッシュに載った状態で、方法の順序を入れ替えながら15回測りました。読んだ全項目を1回ずつ足し合わせる時間も含みます。ばらつきを含む全データは`docs/bench/ch15-windows.csv`と`ch15-wsl2.csv`にあります。

この環境での結果から、3つのことが分かります。

**要求の回数が、いちばん効きます。** 1万項目では、1個ずつ読むと`read_array`の約20倍かかりました。同じバイナリ形式でも、読み方が悪ければ、テキストの解析より遅くなります。

**詰め替えをなくす効果は、それより小さくなります。** Windowsの差は約1.5〜1.7倍です。Windowsでは、読み込みそのものに時間がかかっているためです。読み込みの速いWSL2では、10万項目で約3.8倍の差になりました。

**0で埋める費用は、Windowsでは小さく見えます。** `std::vector`は、要素を作るときに0で埋めます。すぐに上書きするので、無駄な仕事です。ただし、Windowsでの差は約1割で、測定のばらつきと同じくらいでした。

本書の本編では、扱いやすい`std::vector`を使い続けます。0で埋めるのを避ける方法は、データ本体を読む大きなバッファで必要になったときに使います。

## 設計を振り返る

**読まずに済ませる方法もあります。** ファイルの内容をメモリの一部のように見せるメモリマップを使うと、配列を確保せず、触った部分だけが読み込まれます。目次が何百MBにもなるなら、有力な選択肢です。ただし、OSのAPIが必要で、読み込みの失敗を`Error`として受け取れません。第52章で扱います。

**テキスト形式を捨てる必要はありません。** 開発中は、人間が読めるテキストで編集し、作成ツールで一括読み込みできる形に変換すれば、両方の利点を得られます。第3部の構造体は、ゲームが読むための形です。

**1回にまとめれば、いつでも速くなるわけではありません。** 10万項目の中から3項目だけ必要なら、3回に分けて読むほうが、読む量はずっと少なくて済みます。目次を一括で読むのは、ほぼ全部を使うからです。

残っている制約です。

- 読み込みが終わるまで、呼び出した側は待たされます（第6部）
- 記録の中に長さの違う文字列を置けません（第16章）
- 読んだ配列から目的の項目を探すには、先頭から順に見るしかありません（第18章）

これで第3部は終わりです。バイト列を保存する場所、環境によらない並び、破損の検出、一括読み込みがそろいました。第4部では、これらを組み合わせて、たくさんのファイルを1個にまとめるアーカイブを作ります。

## 演習

1. **確認**：1項目24バイトの記録が5万個あります。ヘッダーを確かめてから`read_array`で読むと、`read_at`は何回呼ばれますか。1個ずつ読む場合は何回ですか。
2. **改造**：とても大きな配列を、決めたバイト数以下の要求に分けて読む`read_array_in_parts`を作ってください。読み込みの途中で、進み具合を画面に出せるようにするためです。要求の回数を`CountingDevice`で確かめてください。
3. **設計**：読み込みを速くするため、`std::unordered_map`をそのままディスクに書き、そのまま読み戻したいという提案がありました。なぜできないのでしょうか。検索に使える表を、一括で読めるようにするには、どんな形にすればよいでしょうか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::span、as_writable_bytes](https://en.cppreference.com/w/cpp/container/span/as_bytes)
- [cppreference：std::make_unique_for_overwrite](https://en.cppreference.com/w/cpp/memory/unique_ptr/make_unique)
