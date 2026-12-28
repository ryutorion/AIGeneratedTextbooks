# 第36章　要求の結合と先読み

## この章で作るもの

アーカイブの中で近くにある部分を、1回の要求でまとめて読みます。さらに、もうすぐ使う部分を先に読んでおきます。

第20章で、使う順にデータを並べました。その並べ方を、ゲームの読み込みで活かすための章です。

## 問題：並べたのに、1個ずつ読んでいる

第20章では、すき間が4 KiB以下の読み込みを1回にまとめると、要求の回数が大きく減ることを確かめました。しかし、それは測定用のプログラムの中だけの話でした。

`Streamer`は、頼まれた要求を1個ずつ保存先に渡しています。隣どうしに並んだ4,000個の小さなファイルを頼むと、保存先への要求も4,000回になります。

| 頼む順番 | 要求の出し方 | 保存先への要求 | 読んだ量 | 全部が終わるまで |
|---|---|---:|---:|---:|
| アーカイブと同じ | 1個ずつ | 4,000回 | 10.54 MB | 13.7 ms |
| アーカイブと同じ | まとめる | 12回 | 10.56 MB | 9.9 ms |
| ばらばら | 1個ずつ | 4,000回 | 10.54 MB | 30.3 ms |
| ばらばら | まとめる | 224回 | 11.16 MB | 13.0 ms |

この環境のWindowsで、4 KiBのファイル4,000個を読んだ中央値です。「まとめる」が、この章の結果です。頼む順番がばらばらでも、保存先への要求は大きく減ります。

## 考え方

### 場所を先に知る

まとめるには、読み始める前に、それぞれの部分が保存先のどこにあるかを知る必要があります。ところが、これまでの`FileSystem::read`は、場所を調べて、読んで、展開するまでを一度に行っていました。

そこで、「場所を調べる」だけを行う`plan`を加えます。返すのは、次のような記録の並びです。

`code/ch36/include/hako/file_system.hpp`（抜粋）：

```cpp
// ファイルの一部分が、保存先のどこにあるか。読んだ後の処理も、これだけで決まる
struct StoredPiece {
    BlockDevice* device = nullptr; // ファイルシステムが生きている間は有効
    std::uint64_t offset = 0;
    std::uint32_t stored_size = 0;
    std::uint32_t plain_size = 0; // 展開後の大きさ。stored_sizeと同じなら無圧縮
    std::uint32_t skip = 0;       // 展開後の先頭から、要らない量
    std::uint32_t size = 0;       // 要る量
    ChunkCache* cache = nullptr;  // なければnullptr
    ChunkKey key{};
};
```

アーカイブなら、チャンクごとに1個です。`plan`は目次を見るだけなので、保存先には触りません。

`MemoryFs`や`HostDirFs`には、この形で表せる場所がありません。その場合は`nullopt`を返し、`Streamer`は今までどおり`read`を呼びます。

### 近くのものを、一緒に読む

待っている部分を、2つの順番で並べておきます。

- 急ぐ順：次に処理する要求を選ぶ
- 保存先の位置の順：近くにあるものを探す

まず、最も急ぐものを1個選びます。次に、その場所から後ろと前へ、近くで待っているものを足していきます。

```text
位置の順   [A 優先]  [B]  [C]  ......離れている......  [D]
           └─────────────┘
            1回で読む。BとCは急がないが、ついでに終わる
```

やめるのは、すき間が4 KiBを超えたときと、全体が1 MiBを超えたときです。

すき間を読んで捨てるのは無駄に見えますが、要求を1回増やすより安く済みます。大きさに上限を付けるのは、その間に届いた急ぎの要求を、長く待たせないためです。

### 先読み

動画や音楽のように、前から順に読むことが分かっているデータがあります。次に要る部分を先に読んで、第32章のキャッシュに置いておけば、読む側は待ちません。

本書では、ゲームが`prefetch`で頼む形にします。OSのように、読み方から推測することはしません。何が次に要るかは、ゲームがいちばんよく知っているからです。

## 実装

`code/ch36`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/file_system.hpp` | `StoredPiece`と`plan` |
| `include/hako/piece.hpp`、`src/piece.cpp` | 1個の部分を読み、展開する処理。`ArchiveFs`から移した |
| `src/archive_fs.cpp`、`src/patched_fs.cpp` | `plan`の実装 |
| `include/hako/streamer.hpp`、`src/streamer.cpp` | 要求を部分に分け、まとめて読む |
| `tests/streamer_test.cpp`、`bench/coalesce.*` | テストと測定 |

### 段階1：場所に分ける

`ArchiveFs`の`read`と`plan`は、範囲をチャンクに分けるところまでが同じです。共通の処理を`for_each_piece`にまとめ、1個ごとに行うことだけを変えました。

`code/ch36/src/archive_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> ArchiveFs::read(Node node, std::uint64_t offset, MutableByteSpan dst,
                                    Scratch& scratch) {
    std::size_t done = 0;
    HAKO_TRY(for_each_piece(node, offset, dst.size(), [&](const StoredPiece& piece) {
        const MutableByteSpan part = dst.subspan(done, piece.size);
        done += piece.size;
        return read_piece(piece, part, scratch);
    }));
    return done;
}
```

`code/ch36/src/archive_fs.cpp`（抜粋）：

```cpp
Status ArchiveFs::for_each_piece(Node node, std::uint64_t offset, std::size_t size,
                                 FunctionRef<Status(const StoredPiece&)> visit) const {
    assert(node.index < entries_.size() && node.generation == 1);
    const EntryRecord& entry = entries_[node.index];
    const std::uint64_t rest = entry.size - std::min(offset, entry.size);
    const auto total = static_cast<std::size_t>(std::min<std::uint64_t>(size, rest));
    for (std::size_t done = 0; done < total;) {
        const std::uint64_t at = offset + done;
        const std::uint64_t in_file = at / header_.chunk_size;
        const std::uint64_t begin = in_file * header_.chunk_size;
        const std::size_t index = entry.first_chunk + static_cast<std::size_t>(in_file);
        const ChunkRecord& chunk = chunks_[index];
        StoredPiece piece{
            .device = device_.get(),
            .offset = chunk.offset,
            .stored_size = chunk.stored_size,
            .plain_size = static_cast<std::uint32_t>(
                std::min<std::uint64_t>(header_.chunk_size, entry.size - begin)),
            .skip = static_cast<std::uint32_t>(at - begin),
            .size = 0,
            .cache = cache_.get(),
            .key = {cache_id_, static_cast<std::uint32_t>(index)},
        };
        piece.size = static_cast<std::uint32_t>(
            std::min<std::size_t>(piece.plain_size - piece.skip, total - done));
        if (piece.stored_size == piece.plain_size) { // 無圧縮。必要な部分だけを読む
            piece.offset += piece.skip;
            piece.stored_size = piece.plain_size = piece.size;
            piece.skip = 0;
        }
        HAKO_TRY(visit(piece));
        done += piece.size;
    }
    return {};
}
```

`Streamer`のI/Oスレッドは、もう`ArchiveFs`を呼びません。記録に書かれた場所を保存先から読み、`unpack_piece`で展開するだけです。

### 段階2：まとめる相手を選ぶ

`code/ch36/src/streamer.cpp`（抜粋）：

```cpp
std::vector<Streamer::PartRef> Streamer::take_batch() {
    Request& first = *waiting_.begin()->second;
    while (first.parts[first.next].started) { // 一緒に選ばれて、先に始まったもの
        ++first.next;
    }
    std::vector<PartRef> batch{{&first, first.next}};
    const StoredPiece piece = first.parts[first.next].piece;
    start(batch.front());
    if (!piece.device || options_.max_read == 0) {
        return batch;
    }
    std::uint64_t begin = piece.offset;
    std::uint64_t end = piece.offset + piece.stored_size;
    const auto try_add = [&](std::multimap<Place, PartRef>::iterator it) {
        const PartRef ref = it->second;
        const StoredPiece& near = ref.request->parts[ref.index].piece;
        const std::uint64_t near_end = near.offset + near.stored_size;
        if (near.device != piece.device || near.offset > end + options_.max_gap ||
            near_end + options_.max_gap < begin ||
            std::max(end, near_end) - std::min(begin, near.offset) > options_.max_read) {
            return false;
        }
        begin = std::min(begin, near.offset);
        end = std::max(end, near_end);
        start(ref);
        batch.push_back(ref);
        return true;
    };
    const Place place{piece.device, piece.offset};
    while (true) { // 後ろへ
        const auto it = by_place_.lower_bound(place);
        if (it == by_place_.end() || !try_add(it)) {
            break;
        }
    }
    while (true) { // 前へ
        const auto it = by_place_.lower_bound(place);
        if (it == by_place_.begin() || !try_add(std::prev(it))) {
            break;
        }
    }
    std::ranges::sort(
        batch, {}, [](const PartRef& ref) { return ref.request->parts[ref.index].piece.offset; });
    return batch;
}
```

`by_place_`は、保存先と位置の組をキーにした`std::multimap`です。`start`は、選んだ部分をこの表から外します。同じ部分を2つのスレッドが読むことはありません。

### 段階3：読んで、分ける

`code/ch36/src/streamer.cpp`（抜粋）：

```cpp
Status Streamer::read_batch(std::span<const PartRef> batch, std::vector<std::byte>& buffer,
                            Scratch& scratch) {
    std::vector<const Part*> parts;
    for (const PartRef& ref : batch) {
        const Part& part = ref.request->parts[ref.index];
        const bool cached = part.dst.empty() ? part.piece.cache->contains(part.piece.key)
                                             : read_cached(part.piece, part.dst);
        if (!cached) {
            parts.push_back(&part);
        }
    }
    if (parts.empty()) {
        return {};
    }
    const std::uint64_t begin = parts.front()->piece.offset;
    std::uint64_t end = begin;
    for (const Part* part : parts) {
        end = std::max(end, part->piece.offset + part->piece.stored_size);
    }
    {
        const std::scoped_lock lock(mutex_);
        ++stats_.reads;
        stats_.read_bytes += end - begin;
    }
    const Part& first = *parts.front();
    if (parts.size() == 1 && first.piece.stored_size == first.piece.plain_size) {
        return first.piece.device->read_at(begin, first.dst); // 写さずに、直接読む
    }
    buffer.resize(std::max(buffer.size(), static_cast<std::size_t>(end - begin)));
    const MutableByteSpan stored = std::span(buffer).first(static_cast<std::size_t>(end - begin));
    HAKO_TRY(first.piece.device->read_at(begin, stored));
    for (const Part* part : parts) {
        unpack_piece(part->piece,
                     stored.subspan(static_cast<std::size_t>(part->piece.offset - begin),
                                    part->piece.stored_size),
                     part->dst, scratch);
    }
    return {};
}
```

キャッシュにあるものを先に済ませ、残りを全部含む範囲を1回で読みます。無圧縮の部分が1個だけなら、途中のメモリを使わず、行き先へ直接読みます。

1個の要求が、いくつもの部分に分かれるようになりました。最後の部分が終わったときに、完了を知らせます。

### 段階4：先読み

`code/ch36/src/streamer.cpp`（抜粋）：

```cpp
Status Streamer::prefetch(FileHandle file, std::uint64_t offset, std::size_t size) {
    auto shared = vfs_.share(file);
    HAKO_TRY(shared);
    auto added = std::make_shared<Request>(
        Request{.rank = {Priority::background, Clock::time_point::max(), {++last_id_}},
                .file = std::move(*shared),
                .request = {.file = file}});
    std::vector<StoredPiece> pieces;
    added->file->plan(offset, size, pieces);
    for (const StoredPiece& piece : pieces) {
        if (piece.cache && piece.stored_size != piece.plain_size &&
            !piece.cache->contains(piece.key)) {
            added->parts.push_back({piece});
        }
    }
    add(std::move(added));
    return {};
}
```

先読みも、行き先のない要求として、同じ待ち行列に入れます。優先度は`background`です。急ぐ読み込みの邪魔をしません。

## テスト

まとめる処理が正しいかどうかは、読んだ中身と、保存先への要求の回数の両方で確かめます。

`code/ch36/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: neighbors in the archive are read together") {
    hako::MemoryFs source;
    std::vector<hako::VPath> paths;
    for (std::size_t i = 0; i < 100; ++i) {
        paths.push_back(hako::VPath::parse(std::format("{:02}", i)).value());
        const auto data = bench::make_content(static_cast<bench::Content>(i % 3), 3000, i);
        CHECK(source.write_file(paths.back(), data).has_value());
    }
    const auto device = std::make_shared<hako::MemoryDevice>();
    CHECK(hako::pack(source, paths, *device).has_value());
    for (const std::uint32_t max_read : {0u, 50'000u, 1u << 20}) {
        // GateFsで最初の要求を止めておき、その間に100個を並べる
        const auto gate = std::make_shared<GateFs>();
        CHECK(gate->write_file(file_a, bytes("x")).has_value());
        hako::Vfs vfs(hako::ArchiveFs::mount(device).value());
        CHECK(vfs.mount(hako::VPath::parse("gate").value(), gate).has_value());
        Streamer streamer(vfs, {.max_read = max_read});
        std::array<std::byte, 1> one{};
        CHECK(streamer.submit({.file = vfs.open("gate/a").value(), .dst = one}).has_value());
        gate->wait_entered(1);
        std::vector<std::vector<std::byte>> results(paths.size(), std::vector<std::byte>(3000));
        for (std::size_t i = 0; i < paths.size(); ++i) {
            const std::size_t which = i * 37 % paths.size(); // ばらばらの順に頼む
            CHECK(streamer.submit({.file = vfs.open(paths[which]).value(), .dst = results[which]})
                      .has_value());
        }
        gate->let_through(1);
        streamer.wait_all();
        for (std::size_t i = 0; i < paths.size(); ++i) {
            CHECK(results[i] == bench::make_content(static_cast<bench::Content>(i % 3), 3000, i));
        }
        const std::uint64_t reads = streamer.stats().reads;
        CHECK(max_read == 0        ? reads == 100
              : max_read == 50'000 ? reads > 1 && reads < 12
                                   : reads == 1);
    }
}
```

100個をばらばらの順に頼んでも、1 MiBまでまとめてよければ、要求は1回になります。

```powershell
.\out\msvc\tests\Release\hako-tests.exe streamer:
```

```text
[ ok ] streamer: submit returns before the read finishes
[ ok ] streamer: destroyed while requests are waiting
[ ok ] streamer: a callback can submit the next request
[ ok ] streamer: many threads read every kind of file system
[ ok ] streamer: priority, then deadline, then order
[ ok ] streamer: a canceled request completes exactly once
[ ok ] streamer: neighbors in the archive are read together
[ ok ] streamer: prefetched data needs no more reads
8 run, 0 failed
```

## 効果を測る

```powershell
.\out\msvc\bench\Release\hako-bench.exe coalesce --rounds 9
```

前半の結果は、「問題」の節に示した表です。ばらばらに頼んだときの要求は、12回ではなく224回でした。I/Oスレッドは、頼み終わるのを待たずに読み始めます。始めのころは、まだ近くの相手が並んでいません。

データがページキャッシュに載っているので、1回の要求は数マイクロ秒で済みます。それでも、ばらばらの場合は半分以下の時間になりました。1回ごとの待ち時間が長い保存先なら、差はもっと開くはずですが、この環境では確かめていません。

後半は先読みです。16 MiBの表のデータを、16 KiBずつ順に読みます。1回ごとに、100マイクロ秒の処理をはさみます。読み込みの呼び出しから戻るまでの時間を測りました。

| 先読み | 待ち時間の中央値 | 99パーセンタイル | 最大 |
|---|---:|---:|---:|
| なし | 0.3 µs | 48.8 µs | 80.1 µs |
| 256 KiB先まで | 0.5 µs | 1.4 µs | 80.8 µs |

64 KiBのチャンクを展開すると、続く3回はキャッシュから読めます。そのため、中央値はどちらも小さな値です。違いは、4回に1回の、展開を待つ読み込みに出ます。先読みをすると、99パーセンタイルが49マイクロ秒から1.4マイクロ秒になりました。

最大値は変わりません。最初の1回は、先読みが間に合わないからです。

## 設計を振り返る

**まとめる効果は、並べ方で決まります。** 使う順に並んでいないアーカイブでは、近くに相手が見つかりません。第20章の配置と、この章の処理は、2つそろって初めて効果が出ます。

**急がないものが、先に終わることがあります。** 近くにあるというだけで、`background`の要求が一緒に読まれます。読む側の時間はほとんど延びないので、損はありません。

**すき間と大きさの値は、保存先によって変わります。** 1回の要求に時間がかかる保存先ほど、大きくまとめるほうが得です。ハードディスクなら、すき間を数百KiBまで許してもよいでしょう。`StreamerOptions`で変えられるようにしました。

**先読みには、やりすぎがあります。** キャッシュより多く先読みすると、使う前に捨てられます。読む速さと処理の速さから、少し余裕を持たせた量を決めてください。

**頼む側でまとめる方法もあります。** 地図1枚分のファイルを、最初から1個のファイルにまとめておけば、この章の処理はなくても済みます。その代わり、1個だけを読むときに無駄が出ます。

残っている制約です。

- 展開が、I/Oスレッドの中で行われる。その間、次の読み込みが始まらない（次章）

## 演習

1. **確認**：位置0から10,000バイト、12,000から5,000バイト、30,000から1,000バイトの3つの部分が待っています。すき間の上限が4,096バイトのとき、何回の要求で、合計何バイトを読みますか。
2. **改造**：まとめて読んだときに捨てた量を、`StreamerStats`に加えてください。
3. **設計**：第20章の「使う順の一覧」を、ゲームを遊びながら自動で作るには、`Streamer`に何を加えますか。

解答例は[付録E](appendix-e.md)にあります。
