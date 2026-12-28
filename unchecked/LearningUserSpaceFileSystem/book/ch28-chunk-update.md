# 第28章　チャンク単位の更新

## この章で作るもの

手元の古いアーカイブから使える部分を写し、足りない部分だけを受け取って、新しいアーカイブを組み立てます。

できあがるのは、最初から新しい版を配った場合と、1バイトも違わないアーカイブです。追加アーカイブのように、古いデータが残ったり、読み込みの順序が崩れたりしません。

## 問題：追加アーカイブは、積もっていく

第26章の追加アーカイブは、本体に手を付けませんでした。その代わり、更新を重ねるほど、使われないデータと、読み込みの跳びが増えていきます。

丸ごと配り直せば、きれいな状態に戻ります。しかし、中身の95%は、すでに遊ぶ人の手元にあります。**手元にあるものを、もう一度受け取るのは無駄です。**

## 考え方

### 断片の一覧を先に受け取る

新しいアーカイブを、小さな**断片（piece）**に分け、それぞれのハッシュを並べた一覧を作ります。この一覧を**マニフェスト（manifest）**と呼びます。

```mermaid
sequenceDiagram
    participant C as 遊ぶ人のパソコン
    participant S as 配布元
    C->>S: 新しい版のマニフェストをください
    S-->>C: マニフェスト
    Note over C: 手元の断片のハッシュと比べる
    C->>S: 足りない断片をください
    S-->>C: 断片
    Note over C: 位置のとおりに並べて、完成
```

配布元が用意するのは、新しいアーカイブと、そのマニフェストだけです。断片は「アーカイブの、この位置からこの長さ」と頼めばよく、普通のウェブサーバーが持つ、ファイルの一部だけを返す機能で足ります。

**相手がどの版を持っていても、同じ仕組みで更新できます。** v1からでも、v5からでも、足りないものだけを受け取ります。版の組み合わせごとにパッチを作る必要がありません。

### どこで区切るか

第27章で見たとおり、決まった大きさで区切ると、位置のずれに弱くなります。

ここでは、チャンクの先頭で区切ります。チャンクは独立して圧縮してあるので、変更のないチャンクは、位置が動いても同じバイト列のままです。ハッシュで探せば、どこにあっても見つかります。

チャンク以外の部分も必要です。ヘッダーで1個、目次は64 KiBごとに1個とします。チャンクの後ろのすき間は、そのチャンクの断片に含めます。こうすると、断片を並べただけで、アーカイブの全体がすき間なく埋まります。

### 形式

マニフェストは、アーカイブとは別のファイルです。実行中のゲームは使いません。ヘッダーは80バイトです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | char[8] | `magic` | `HAKOMAN`と0 |
| 8 | u32 | `version` | 1 |
| 12 | u32 | `piece_count` | 断片の数 |
| 16 | u64 | `file_size` | アーカイブの大きさ |
| 24 | u64×2 | `archive_id` | アーカイブの`toc_hash` |
| 40 | u64×2 | `pieces_hash` | 断片の一覧全体のハッシュ |
| 56 | u32×5 | `reserved` | 0 |
| 76 | u32 | `header_crc` | 先頭76バイトのCRC32C |

その後に、断片の記録が続きます。1個32バイトです。

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u64×2 | `hash` | 断片の中身のハッシュ |
| 16 | u64 | `offset` | アーカイブの中の位置 |
| 24 | u32 | `size` | 大きさ |
| 28 | u32 | `reserved` | 0 |

断片の一覧が壊れていると、間違ったものを組み立ててしまいます。更新のときは、必ず`pieces_hash`で確かめます。「受け取るときに確かめ、実行中は信頼する」という、第3章からの方針どおりです。

## 実装

`code/ch28`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/manifest.hpp`、`src/manifest.cpp` | マニフェスト |
| `include/hako/update.hpp`、`src/update.cpp` | 組み立てと検査 |
| `tools/hako_patch.cpp` | `manifest`と`update` |
| `tests/update_test.cpp`、`tests/stopping_device.hpp` | テスト。途中で止まる保存先 |

### 段階1：区切る位置を決める

`code/ch28/src/manifest.cpp`（抜粋）：

```cpp
std::vector<std::uint64_t> piece_starts(const ArchiveFs& archive) {
    const ArchiveHeader& header = archive.header();
    std::vector<std::uint64_t> starts{0, header.header_size};
    for (const ChunkRecord& chunk : archive.chunks()) {
        starts.push_back(chunk.offset); // 後ろの詰め物は、このチャンクの断片に含める
    }
    for (std::uint64_t at = header.toc_offset; at < header.file_size; at += max_plain_piece) {
        starts.push_back(at);
    }
    starts.push_back(header.file_size);
    std::ranges::sort(starts);
    const auto rest = std::ranges::unique(starts); // 空のアーカイブで、同じ位置が2回現れる
    starts.erase(rest.begin(), rest.end());
    return starts;
}
```

### 段階2：組み立てる

`code/ch28/src/update.cpp`（抜粋）：

```cpp
Result<UpdateReport> apply_update(BlockDevice& old_archive, const Manifest& old_manifest,
                                  const Manifest& new_manifest, BlockDevice& out,
                                  FetchPiece fetch) {
    std::map<Hash128, const PieceRecord*> old_pieces;
    for (const PieceRecord& piece : old_manifest.pieces) {
        old_pieces.emplace(piece.hash, &piece);
    }
    if (out.size() != new_manifest.header.file_size) {
        HAKO_TRY(out.resize(0));
        HAKO_TRY(out.resize(new_manifest.header.file_size)); // 空き容量の不足に、最初に気づく
    }

    UpdateReport report;
    std::vector<std::byte> data;
    const auto place = [&](const PieceRecord& piece) -> Status {
        data.resize(piece.size);
        HAKO_TRY(out.read_at(piece.offset, data));
        if (hash128(data) == piece.hash) { // 前回、ここまで進んでいた
            report.resumed += piece.size;
            return {};
        }
        const auto old = old_pieces.find(piece.hash);
        bool reused = false;
        if (old != old_pieces.end() && old->second->size == piece.size) {
            HAKO_TRY(old_archive.read_at(old->second->offset, data));
            reused = hash128(data) == piece.hash; // 手元のデータが壊れていれば、受け取り直す
        }
        if (!reused) {
            HAKO_TRY(fetch(piece, data));
            if (hash128(data) != piece.hash) {
                return fail(Error::corrupt);
            }
        }
        (reused ? report.reused : report.downloaded) += piece.size;
        return out.write_at(piece.offset, data);
    };

    const std::span<const PieceRecord> pieces(new_manifest.pieces);
    for (const PieceRecord& piece : pieces.subspan(1)) {
        HAKO_TRY(place(piece));
    }
    HAKO_TRY(place(pieces[0])); // ヘッダーは最後。途中のものは、アーカイブとして開けない
    HAKO_TRY(out.flush());
    HAKO_TRY(verify_pieces(out, new_manifest));
    return report;
}
```

1個の断片について、次の順に試します。

1. 出力に、もう正しいものがあるか。あれば、前回の続きなので飛ばす
2. 古いアーカイブに同じハッシュのものがあるか。あれば写す
3. なければ、`fetch`で受け取る

`fetch`は、受け取り方を外から渡すための関数です。本書では、配布元の代わりに手元のファイルから読みます。通信の処理は、この関数の中だけで完結します。

2と3では、書く前に必ずハッシュを確かめます。手元の古いアーカイブが壊れていれば、写さずに受け取ります。**遊ぶ人のファイルが少し壊れていても、更新のついでに直ります。**

### 段階3：途中のものを、完成品に見せない

組み立ての途中で電源が落ちると、作りかけのファイルが残ります。これをアーカイブとして開いてしまうと、中身の一部が0になったデータを読むことになります。

そこで、ヘッダーの断片を最後に書きます。それまでは先頭が0なので、`ArchiveFs`は`bad_magic`で断ります。

最初に`resize`で全体の大きさを確保するのは、空き容量が足りないことに、早く気づくためです。受け取り終わる直前に失敗するより、ずっと親切です。

### 段階4：ツール

```powershell
.\out\msvc\tools\Release\hako-patch.exe manifest v2.hako v2.manifest
.\out\msvc\tools\Release\hako-patch.exe update v1.hako v2.manifest v2.hako new.hako
```

2行目の`v2.hako`は、配布元の代わりです。

## テスト

途中で止まることを再現するために、決めた回数だけ書き込みに成功し、その後は失敗し続ける保存先を作りました。止まる回の書き込みは、半分だけが届きます。

`code/ch28/tests/stopping_device.hpp`（抜粋）：

```cpp
class StoppingDevice : public hako::BlockDevice {
public:
    // 止まる回の書き込みは、前半だけが届く
    StoppingDevice(hako::BlockDevice& inner, std::size_t writes) : inner_(inner), left_(writes) {}

    bool stopped() const { return stopped_; }

    hako::Status read_at(std::uint64_t offset, hako::MutableByteSpan dst) override {
        return stopped_ ? hako::fail(hako::Error::io) : inner_.read_at(offset, dst);
    }
    hako::Status write_at(std::uint64_t offset, hako::ByteSpan src) override {
        if (!stopped_ && left_ > 0) {
            --left_;
            return inner_.write_at(offset, src);
        }
        if (!stopped_) {
            stopped_ = true;
            if (const auto status = inner_.write_at(offset, src.first(src.size() / 2)); !status) {
                return status;
            }
        }
        return hako::fail(hako::Error::io);
    }
    hako::Status flush() override {
        return stopped_ ? hako::fail(hako::Error::io) : inner_.flush();
    }
    std::uint64_t size() const override { return inner_.size(); }
    hako::Status resize(std::uint64_t size) override {
        return stopped_ ? hako::fail(hako::Error::io) : inner_.resize(size);
    }
    hako::DeviceCaps caps() const override { return inner_.caps(); }

private:
```

これを使い、**すべての書き込みの位置で1回ずつ止めて**、やり直します。

`code/ch28/tests/update_test.cpp`（抜粋）：

```cpp
HAKO_TEST("update: stop at every write, then resume") {
    const auto versions = make_versions(30, 2);
    const Version& v1 = versions[0];
    const Version& v2 = versions[1];
    std::size_t stops = 0;
    for (bool stopped = true; stopped; ++stops) {
        MemoryDevice out;
        StoppingDevice device(out, stops);
        const auto first = hako::apply_update(*v1.archive, v1.manifest, v2.manifest, device,
                                              fetch_from(*v2.archive));
        stopped = device.stopped();
        CHECK_EQ(first.has_value(), !stopped);
        if (stopped) {
            CHECK(!hako::ArchiveFs::mount(std::shared_ptr<MemoryDevice>(&out, [](auto*) {})));
        }
        const auto second =
            hako::apply_update(*v1.archive, v1.manifest, v2.manifest, out, fetch_from(*v2.archive))
                .value();
        CHECK(same_bytes(out, *v2.archive));
        // 書き終えていた断片は、やり直さない
        const auto& pieces = v2.manifest.pieces;
        const std::uint64_t done =
            stops < pieces.size() - 1 ? pieces[stops + 1].offset - pieces[1].offset : 0;
        CHECK(second.resumed >= done);
    }
    CHECK_EQ(stops, v2.manifest.pieces.size() + 1);
}
```

確かめているのは3つです。止まったものは、アーカイブとして開けないこと。やり直せば、必ず正しく完成すること。書き終えていた断片は、やり直さないこと。

壊れたデータを受け取った場合と、手元の古いアーカイブが壊れている場合も調べます。

`code/ch28/tests/update_test.cpp`（抜粋）：

```cpp
HAKO_TEST("update: damaged data is never accepted") {
    const auto versions = make_versions(30, 2);
    const Version& v1 = versions[0];
    const Version& v2 = versions[1];
    const auto apply = [&](auto&& fetch) {
        MemoryDevice out;
        const auto report = hako::apply_update(*v1.archive, v1.manifest, v2.manifest, out, fetch);
        CHECK(!report || same_bytes(out, *v2.archive));
        return report;
    };
    const std::uint64_t normal = apply(fetch_from(*v2.archive))->downloaded;

    // 受け取ったデータが壊れている
    CHECK(apply([](const hako::PieceRecord&, hako::MutableByteSpan dst) {
              std::ranges::fill(dst, std::byte{0});
              return hako::Status();
          }).error() == Error::corrupt);

    // 手元の古いアーカイブが壊れている。その断片も受け取って、正しく完成させる
    CHECK(v1.archive->write_at(1000, hako::bytes_of(std::uint64_t{12345})).has_value());
    CHECK(apply(fetch_from(*v2.archive))->downloaded > normal);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe update:
```

```text
[ ok ] update: only the missing pieces are downloaded
[ ok ] update: a manifest covers the whole archive and survives saving
[ ok ] update: damaged data is never accepted
[ ok ] update: stop at every write, then resume
4 run, 0 failed
```

## 効果を測る

第25章のデータで、v1からv2へ更新しました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-methods --rounds 9
```

| 方式 | 配布量 | 適用時間 | 空き容量 | 書き込み量 | 更新後に全部を読む | 跳び |
|---|---:|---:|---:|---:|---:|---:|
| 丸ごと | 28.24 MB | 67 ms | 28.24 MB | 28.24 MB | 20.6 ms（20.0〜21.3） | 1 |
| 追加アーカイブ | 1.39 MB | 8 ms | 1.39 MB | 1.39 MB | 20.8 ms（20.4〜22.1） | 108 |
| チャンク単位 | 1.45 MB | 62 ms | 28.24 MB | 28.24 MB | 20.2 ms（20.0〜20.6） | 1 |

この環境のWindowsでの中央値です。「チャンク単位」の配布量には、マニフェストも含めました。1,000個のファイルで約73 KBです。適用時間に、受信の時間は含みません。手元の古い版のマニフェストは、前回の更新で保存してあるものとしています。

配布量は、追加アーカイブとほぼ同じです。できあがったアーカイブは、丸ごと配ったものと同じなので、跳びも1回に戻りました。

代わりに、書き込み量と空き容量は、丸ごと配る場合と同じです。100 GBのゲームなら、変更がわずかでも、100 GBを書き直すことになります。

## 設計を振り返る

**この方式が負けるのは、大きなアーカイブの小さな更新です。** 書き込む量が、変更の量ではなく、アーカイブの大きさで決まるからです。対策は、アーカイブを数百MBから数GBに分けることです。変わったアーカイブだけを組み立て直せば済みます。

**使用中のファイルを、その場で書き換えれば速い、とは考えません。** 空き容量も書き込みも減りますが、途中で止まると、新しい版でも古い版でもないファイルが残ります。

**断片をまとめて受け取る工夫もあります。** 断片ごとに1回ずつ頼むと、通信の往復の時間が積み重なります。隣り合う断片は、1回の要求にまとめるべきです。本書の`fetch`は、1個ずつ呼ばれます。製品にするなら、必要な断片の一覧を先に作り、まとめて頼む形に変えてください。

**ストアの配信と、考え方は同じです。** 違うのは、区切り方です。ストアは中身の形式を知らないので、決まった大きさで区切ります。本書の方式は、アーカイブの形式を知っているので、チャンクに合わせて区切れます。

残っている制約です。

- チャンクの中の1バイトが変わっただけで、チャンク全体を受け取る（第29章）
- 組み立てたものに、安全に切り替える手順がない（第30章）

## 演習

1. **確認**：100 GBのアーカイブで、断片が平均30 KBだとします。マニフェストは、およそ何MBになりますか。
2. **改造**：受け取る必要のある断片を先に集め、位置が続いているものを1つの範囲にまとめる関数を作ってください。
3. **設計**：マニフェストが大きすぎるとき、どうすれば小さくできますか。小さくすると、何が悪くなりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [RFC 9110：Range Requests](https://www.rfc-editor.org/rfc/rfc9110.html#name-range-requests)（ファイルの一部だけを受け取るHTTPの機能）
