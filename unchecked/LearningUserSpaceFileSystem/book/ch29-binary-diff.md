# 第29章　バイナリ差分

## この章で作るもの

敵の体力を1つ変えただけでも、前章の方式では、そのチャンク全体を配ります。この章では、チャンクの中の違いだけを配ります。

2つのバイト列の違いを表す差分の形式を作り、それを使って、古いアーカイブから新しいアーカイブを組み立てます。

## 問題：圧縮したデータは、差分に向かない

この章で作る差分を使って、先に確かめておきます。64 KiBのデータを少しだけ変え、変更前との差分の大きさを測りました。「圧縮後」は、LZ4で圧縮したものどうしの差分です。「圧縮前」は、元のデータどうしの差分です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe delta-input
```

| データ | 変更 | 圧縮後の大きさ | 圧縮後の差分 | 圧縮前の差分 |
|---|---|---:|---:|---:|
| 表 | 1か所の値 | 22,914 | 860 | 10 |
| 表 | 100か所の値 | 23,286 | 7,417 | 486 |
| 表 | 100バイトを挿入 | 22,934 | 2,381 | 60 |
| 頂点データ | 1か所の値 | 33,623 | 26 | 16 |
| 頂点データ | 100か所の値 | 33,897 | 1,891 | 500 |
| 頂点データ | 100バイトを挿入 | 33,672 | 638 | 72 |

元のデータでは1バイトの変更でも、圧縮後の差分は860バイトになることがあります。LZ4の圧縮は、すでに書いた内容から一致を探します。1か所が変わると、その後しばらく、選ばれる一致の位置や長さが変わるからです。

LZ4はバイト単位の単純な形式なので、これでもましなほうです。文字の出やすさに応じてビット単位で詰める形式では、1か所の変更が、それより後ろのほとんどに広がります。

**差分は、展開したデータどうしで取ります。**

## 考え方

### 写すか、足すか

新しいデータを、2種類の命令で作ります。

- **足す**：差分の中にあるデータを、そのまま置く
- **写す**：古いデータの、ある位置からある長さを写す

第21章のLZ4と似ています。LZ4は「自分がすでに書いた内容」から写しましたが、差分は「古い版のデータ」から写します。

```text
古い  name=slime hp=10 attack=3
新しい name=slime hp=250 attack=3
```

この場合は、次の並びになります。

1. 古いほうの先頭から、14文字を写す（`name=slime hp=`）
2. `25`を足す
3. 古いほうの15文字目から、10文字を写す（`0 attack=3`）

「`10`が`250`に変わった」と人間は考えますが、`0`は両方にあるので、そこも写せます。

### 数値を短く書く

命令の中の数値は、小さいことがほとんどです。7ビットずつに分け、続きがあるときだけ最上位のビットを1にします。127までなら1バイトで済みます。この書き方を、**可変長の整数（variable-length integer）**と呼びます。

写す位置は、「前に写した所の続き」からの差で書きます。値を書き換えただけなら、ちょうど同じだけ進んだ位置から再開するので、差は0に近くなります。負の差も短く書けるように、0、-1、1、-2、……を、0、1、2、3、……に直してから書きます。

上の例の差分は、8バイトになります。

| バイト | 意味 |
|---|---|
| `00` | 足すのは0個 |
| `0e 00` | 14個を、続きの位置（先頭）から写す |
| `02 32 35` | `25`の2個を足す |
| `0a 02` | 10個を、続きの位置から1つ先で写す |

### チャンクの差分から、アーカイブへ

配る相手の手元にあるのは、圧縮されたチャンクです。新しいチャンクは、次の手順で作ります。

```mermaid
flowchart LR
    o["古いチャンク"] -->|展開| p["古い中身"] -->|差分を当てる| q["新しい中身"] -->|圧縮| n["新しいチャンク"]
```

最後に圧縮し直すので、**開発側とまったく同じ圧縮結果にならなければなりません**。本書のLZ4圧縮は、同じ入力からは必ず同じ出力を作ります。それでも、将来の改良で結果が変わるかもしれません。当てた後にハッシュを確かめれば、違ったことには気づけます。

圧縮のしかたがまちまちなデータも、この方法では扱えません。開発側で一度組み立ててみて、元どおりにならなければ、チャンクをそのまま配ります。

### 古い中身のどこと比べるか

ファイルの全体どうしで差分を取るのが理想ですが、1 GBのファイルなら、メモリも1 GB必要になります。

新しいチャンク1個に対し、古いファイルの同じ位置と、その前後1チャンクずつ、合わせて3チャンク分だけを見ることにします。64 KiBまでのずれなら見つけられ、メモリは一定で済みます。

## 実装

`code/ch29`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/delta.hpp`、`src/delta.cpp` | バイト列どうしの差分 |
| `include/hako/binary_patch.hpp`、`src/binary_patch.cpp` | アーカイブどうしの差分 |
| `tools/hako_patch.cpp` | `diff`と`apply` |
| `tests/delta_test.cpp`、`tests/binary_patch_test.cpp` | テスト |

### 段階1：差分を作る

`code/ch29/src/delta.cpp`（抜粋）：

```cpp
std::vector<std::byte> make_delta(ByteSpan from, ByteSpan to) {
    // fromの全部の位置を、8バイトの並びから引けるようにする
    std::vector<std::uint32_t> positions(std::size_t{1} << hash_bits); // 位置+1。0は未使用
    for (std::size_t i = 0; i + min_match <= from.size(); ++i) {
        positions[slot_of(load64(from.data() + i))] = static_cast<std::uint32_t>(i + 1);
    }

    std::vector<std::byte> delta;
    std::size_t anchor = 0;   // まだ書いていない新しいデータの始まり
    std::size_t expected = 0; // 前のコピーの続きなら、ここから写すはず
    std::size_t at = 0;
    while (at + min_match <= to.size()) {
        const std::uint64_t head = load64(to.data() + at);
        const auto matches = [&](std::size_t source) {
            return source + min_match <= from.size() && load64(from.data() + source) == head;
        };
        std::size_t source = expected + (at - anchor); // 値だけが変わった場合は、ここで見つかる
        if (!matches(source)) {
            const std::size_t candidate = positions[slot_of(head)];
            if (candidate == 0 || !matches(candidate - 1)) {
                ++at;
                continue;
            }
            source = candidate - 1;
        }
        std::size_t length = min_match;
        while (source + length < from.size() && at + length < to.size() &&
               from[source + length] == to[at + length]) {
            ++length;
        }
        while (at > anchor && source > 0 && from[source - 1] == to[at - 1]) { // 前にも延ばす
            --at;
            --source;
            ++length;
        }
        write_number(delta, at - anchor);
        delta.insert(delta.end(), to.begin() + static_cast<std::ptrdiff_t>(anchor),
                     to.begin() + static_cast<std::ptrdiff_t>(at));
        write_number(delta, length);
        write_number(delta, to_unsigned(static_cast<std::int64_t>(source) -
                                        static_cast<std::int64_t>(expected)));
        at += length;
        anchor = at;
        expected = source + length;
    }
    if (anchor < to.size()) {
        write_number(delta, to.size() - anchor);
        delta.insert(delta.end(), to.begin() + static_cast<std::ptrdiff_t>(anchor), to.end());
    }
    return delta;
}
```

第22章の圧縮と、ほとんど同じ形をしています。違いは3つです。

- 古いデータの全部の位置を、先に表に入れておく
- 表を引く前に、「前の続きの位置」を試す。数値を書き換えただけなら、ほとんどがここで当たる
- 見つかった一致を、前にも延ばす。1文字の`0`まで写せたのは、このため

### 段階2：差分を当てる

`code/ch29/src/delta.cpp`（抜粋）：

```cpp
void apply_delta(ByteSpan from, ByteSpan delta, MutableByteSpan to) {
    std::size_t in = 0;
    std::size_t out = 0;
    std::int64_t expected = 0;
    while (out < to.size()) {
        const auto literals = static_cast<std::size_t>(read_number(delta, in));
        assert(literals <= delta.size() - in && literals <= to.size() - out);
        std::ranges::copy(delta.subspan(in, literals),
                          to.begin() + static_cast<std::ptrdiff_t>(out));
        in += literals;
        out += literals;
        if (out == to.size()) {
            break; // 最後は、新しいデータで終わることがある
        }
        const auto length = static_cast<std::size_t>(read_number(delta, in));
        const std::int64_t source = expected + to_signed(read_number(delta, in));
        assert(length <= to.size() - out);
        const ByteSpan match = from.subspan(static_cast<std::size_t>(source), length);
        std::ranges::copy(match, to.begin() + static_cast<std::ptrdiff_t>(out));
        out += length;
        expected = source + static_cast<std::int64_t>(length);
    }
    assert(in == delta.size());
}
```

### 段階3：部分ごとの作り方

パッチは、新しいアーカイブの部分ごとに、作り方を1個ずつ記録します。

`code/ch29/include/hako/binary_patch.hpp`（抜粋）：

```cpp
enum class PatchKind : std::uint32_t {
    copy,           // 古いアーカイブのsourceから写す
    data,           // パッチの中のデータをそのまま使う
    delta,          // 古いアーカイブのsourceからの範囲に、差分を当てる
    file_delta,     // 古いファイルを展開した範囲に差分を当て、そのまま使う
    file_delta_lz4, // 同じく差分を当て、圧縮し直して使う
};
```

記録は1個56バイトです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u64×2 | `hash` | できあがる部分のハッシュ |
| 16 | u64 | `offset` | 新しいアーカイブの中の位置 |
| 24 | u32 | `size` | 大きさ |
| 28 | u32 | `kind` | 作り方 |
| 32 | u64 | `source` | 古いほうの位置 |
| 40 | u32 | `source_size` | 古いほうの大きさ |
| 44 | u32 | `source_entry` | 古いアーカイブのファイルの番号 |
| 48 | u32 | `plain_size` | 圧縮する前の大きさ |
| 52 | u32 | `data_size` | パッチの中のデータの大きさ |

ほとんどの部分は、変わっていないので`copy`です。続いているコピーは、1 MiBまで1個の記録にまとめます。変更の少ない大きなアーカイブで、記録が増えすぎないようにするためです。

`code/ch29/src/binary_patch.cpp`（抜粋）：

```cpp
// 記録のとおりに、1つの部分を組み立てる。作る側と当てる側の両方で使う
Result<std::vector<std::byte>> build(const PatchRecord& record, ByteSpan data, ArchiveFs& old,
                                     BlockDevice& old_device, Scratch& scratch) {
    if (record.kind == PatchKind::copy) {
        return read_bytes(old_device, record.source, record.size);
    }
    if (record.kind == PatchKind::data) {
        return std::vector<std::byte>(data.begin(), data.end());
    }
    const auto source = record.kind == PatchKind::delta
                            ? read_bytes(old_device, record.source, record.source_size)
                            : read_file(old, Node{record.source_entry, 1}, record.source,
                                        record.source_size, scratch);
    HAKO_TRY(source);
    std::vector<std::byte> result(record.kind == PatchKind::delta ? record.size
                                                                  : record.plain_size);
    apply_delta(*source, data, result);
    if (record.kind == PatchKind::file_delta_lz4) {
        result = lz4_compress(result);
    }
    result.resize(record.size); // チャンクの後ろの詰め物は0
    return result;
}
```

この`build`は、パッチを作る側と当てる側の両方で使います。作る側は、差分を作った後で実際に`build`を呼び、元どおりにならなければ`data`に切り替えます。

`code/ch29/src/binary_patch.cpp`（抜粋）：

```cpp
        // 本当に元どおりになるかを、当てる側と同じ処理で確かめておく
        if (record.kind != PatchKind::copy && delta.size() < bytes->size() * 9 / 10) {
            const auto rebuilt = build(record, delta, *old_, *from_, scratch_);
            HAKO_TRY(rebuilt);
            if (*rebuilt == *bytes) {
                report.delta += piece.size;
                report.delta_data += delta.size();
                append(record, delta);
                return {};
            }
        }
```

目次も、差分の対象にします。位置がずれると大量の数値が変わりますが、ハッシュや名前はそのままなので、半分以上は写せます。

### 段階4：適用する

適用の流れは、前章の`apply_update`と同じです。ヘッダーは最後に書き、途中で止まったら続きから進めます。違うのは、始める前に、手元のアーカイブが正しい版かどうかを確かめることです。

`code/ch29/src/binary_patch.cpp`（抜粋）：

```cpp
    if (header->from_id != (*old)->header().toc_hash) {
        return fail(Error::wrong_base);
    }
```

前章の方式は、どの版からでも更新できました。バイナリ差分は、v1からv2へのパッチなら、v1にしか使えません。

## テスト

差分は、無作為に編集したデータ200組で確かめます。書き換え、挿入、削除を混ぜます。

`code/ch29/tests/delta_test.cpp`（抜粋）：

```cpp
HAKO_TEST("delta: edits of every kind") {
    bench::Random random(29);
    for (int i = 0; i < 200; ++i) {
        const auto content = static_cast<bench::Content>(i % 3);
        const auto from = bench::make_content(content, 1 + random.next() % 5000, random.next());
        auto to = from;
        for (std::uint64_t edits = random.next() % 6; edits > 0; --edits) {
            const auto at = [&] {
                return to.begin() + static_cast<std::ptrdiff_t>(random.next() % (to.size() + 1));
            };
            const auto more = bench::make_content(content, random.next() % 50, random.next());
            const std::uint64_t kind = random.next() % 3;
            if (kind == 0) {
                to.insert(at(), more.begin(), more.end());
            } else if (kind == 1) {
                const auto a = at();
                to.erase(a, a + std::min<std::ptrdiff_t>(30, to.end() - a));
            } else if (!to.empty()) {
                to[random.next() % to.size()] ^= std::byte{1};
            }
        }
        round_trip(from, to);
    }
}
```

アーカイブどうしでは、版を上げる場合だけでなく、飛ばす場合、戻す場合、同じ版の場合も試します。

`code/ch29/tests/binary_patch_test.cpp`（抜粋）：

```cpp
HAKO_TEST("binary patch: rebuilds the new archive byte for byte") {
    const auto archives = make_archives(120, 4);
    for (const auto& [from, to] : {std::pair{0, 1}, {1, 2}, {0, 3}, {3, 0}, {2, 2}}) {
        const auto& old_archive = archives[static_cast<std::size_t>(from)];
        const auto& new_archive = archives[static_cast<std::size_t>(to)];
        MemoryDevice patch;
        CHECK(hako::make_binary_patch(old_archive, new_archive, patch).has_value());
        MemoryDevice out;
        CHECK(hako::apply_binary_patch(old_archive, patch, out).has_value());
        CHECK(same_bytes(out, *new_archive));
        CHECK(patch.size() < new_archive->size() / 4);
    }
}
```

すべての書き込みの位置で止めて、やり直すテストも、前章と同じように行いました。

```powershell
.\out\msvc\tests\Release\hako-tests.exe "binary patch:"
```

```text
[ ok ] binary patch: rebuilds the new archive byte for byte
[ ok ] binary patch: the wrong version and damage are detected
[ ok ] binary patch: stop at every write, then resume
3 run, 0 failed
```

## 効果を測る

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-methods --rounds 9
```

| 方式 | 配布量 | 適用時間 | 空き容量 | 書き込み量 | 更新後に全部を読む | 跳び |
|---|---:|---:|---:|---:|---:|---:|
| 丸ごと | 28.24 MB | 68 ms | 28.24 MB | 28.24 MB | 21.1 ms（20.4〜22.1） | 1 |
| 追加アーカイブ | 1.39 MB | 8 ms | 1.39 MB | 1.39 MB | 21.1 ms（20.6〜21.5） | 108 |
| チャンク単位 | 1.45 MB | 63 ms | 28.24 MB | 28.24 MB | 20.1 ms（19.6〜20.9） | 1 |
| バイナリ差分 | 0.43 MB | 65 ms | 28.67 MB | 28.67 MB | 20.2 ms（19.8〜21.2） | 1 |

この環境のWindowsでの中央値です。

配布量は0.43 MBで、チャンク単位の約3割になりました。内訳は次のとおりです。

| 部分 | できあがる量 | パッチの中のデータ |
|---|---:|---:|
| そのまま写す | 26,824,272 | 0 |
| 差分で作る | 1,016,280 | 24,424 |
| そのまま入れる | 397,024 | 397,024 |

変わったチャンク約1.0 MBが、24 KBの差分になりました。残りの397 KBは、新しく加わったファイルと、全部作り直したファイルです。古い版に似たものがないので、差分の取りようがありません。**このデータでは、差分の工夫をさらに重ねても、配布量はほとんど減りません。**

適用時間は、展開と圧縮のやり直しが加わる分、長くなりました。空き容量は、新しいアーカイブに加えて、パッチのファイルの分も必要です。

## 設計を振り返る

**もっと小さな差分を作る方法もあります。** 古いデータの中から最も長い一致を探す方法や、写した部分のわずかな違いを別に符号化する方法です。実行ファイルのように、命令の中の番地が一斉に変わるデータで、大きな効果があります。`bsdiff`や、Zstandardの差分機能が知られています。ゲームの素材では、差が出にくいこともあります。測ってから決めてください。

**版の組み合わせごとに、パッチが要ります。** v5まで進んだとき、どの版からも1回で更新できるようにするには、v1、v2、v3、v4からの4個を用意することになります。順に当てていく方法もあります。第31章で比べます。

**手元のデータが壊れていると、適用できません。** 前章の方式なら、壊れた断片だけを受け取り直せました。バイナリ差分を主に使う場合も、失敗したときのために、チャンク単位の更新か、丸ごとの配布を用意しておく必要があります。

**チャンク単位の更新と、選び方。** 配布量が最も大切で、ほとんどの人が1つ前の版を持っているなら、バイナリ差分です。いろいろな版の人がいて、配布元の準備を簡単にしたいなら、チャンク単位です。

## 演習

1. **確認**：古いデータが`abcdefghij`（10文字）、差分が`00 0a 00 03 78 79 7a`のとき、新しいデータ（13文字）は何ですか。
2. **改造**：差分の中身を読み、「写す」と「足す」の命令を1行ずつ表示する関数を作ってください。
3. **設計**：1 GBの動画ファイルの先頭に、10 MBが挿し込まれました。この章の方式では、どうなりますか。改善するなら、何を変えますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [RFC 3284：The VCDIFF Generic Differencing and Compression Data Format](https://www.rfc-editor.org/rfc/rfc3284.html)（写す命令と足す命令で差分を表す、標準の形式）
- [bsdiff](https://www.daemonology.net/bsdiff/)（実行ファイルの差分を小さくする方法）
