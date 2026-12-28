# 第32章　ブロックキャッシュ

## この章で作るもの

第6部では、ゲームの実行中に、画面を止めずに読み続ける仕組みを作ります。

その最初の部品が、展開したチャンクを取っておく**キャッシュ（cache）**です。小さく分けて読むコードが、同じチャンクを何度も展開しなくて済むようになります。

## 問題：4 KiB読むために、64 KiBを展開する

第23章で、圧縮はチャンクごとに行うと決めました。途中の4 KiBだけが必要でも、64 KiBのチャンクを全部読み、全部展開します。

ファイルを4 KiBずつ順に読むと、1個のチャンクを16回展開することになります。この章の最後の測定では、4 KiBの読み込み1回に約25マイクロ秒かかりました。その大半が、すぐに捨てる60 KiB分の展開です。

呼び出し側が64 KiBずつ読めば、無駄はなくなります。しかし、既存の画像や音声のライブラリには、数バイトから数KiBずつ読むものがたくさんあります。そのたびに呼び出し側を直すのは、現実的ではありません。

## 考え方

### 何を、どの段階で取っておくか

候補は3つあります。

| 取っておくもの | 得られること | 弱点 |
|---|---|---|
| 保存先から読んだままのデータ | 保存先への要求が減る | OSのページキャッシュが、すでにしている |
| 展開したチャンク | 展開のやり直しが減る | メモリを多く使う |
| ファイル全体 | 2回目は何もしなくてよい | ゲームの素材管理が、すでにしている |

OSともゲームとも役割が重ならないのは、2番目です。

さらに、**一部分だけを読んだときに限って**、取っておくことにします。チャンク全体を読む場合は、呼び出し側のメモリに直接展開します。その場合、すぐに読み直される見込みは低く、キャッシュに写す時間のほうが無駄になります。

無圧縮のチャンクも対象にしません。必要な部分だけを直接読めるからです。

### 何から捨てるか

メモリには限りがあるので、予算を決め、あふれたら捨てます。

よく使われる規則は、最後に使ったのが最も古いものから捨てる方法です。**LRU（Least Recently Used）**と呼びます。

予算がチャンク3個分だとして、1、2、3、1、4の順に使うと、次のようになります。

| 使うもの | キャッシュの中（左が新しい） | 結果 |
|---:|---|---|
| 1 | 1 | 外れ |
| 2 | 2 1 | 外れ |
| 3 | 3 2 1 | 外れ |
| 1 | 1 3 2 | 当たり |
| 4 | 4 1 3 | 外れ。2を捨てる |

LRUには、有名な弱点があります。予算より少しだけ多いものを順番に繰り返し使うと、1回も当たりません。次に必要なものを、いつも直前に捨ててしまうからです。これも測定で確かめます。

### 2つのデータ構造を組み合わせる

必要な操作は2つです。番号から探すことと、最も古いものを見つけることです。

- 番号から探すために、ハッシュ表を使う
- 使った順に並べるために、双方向の連結リストを使う。使ったものは先頭に移し、捨てるときは末尾から取る

`std::list`は、要素を移しても、ほかの要素への参照が無効になりません。ハッシュ表に、リストの中の位置を覚えさせておけます。

## 実装

`code/ch32`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/chunk_cache.hpp`、`src/chunk_cache.cpp` | キャッシュ |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | `mount`でキャッシュを受け取る |
| `tests/chunk_cache_test.cpp`、`bench/chunk_cache.*` | テストと測定 |

### 段階1：探す

`code/ch32/src/chunk_cache.cpp`（抜粋）：

```cpp
bool ChunkCache::read(ChunkKey key, std::size_t skip, MutableByteSpan dst) {
    const auto found = index_.find(id_of(key));
    if (found == index_.end()) {
        ++stats_.misses;
        return false;
    }
    ++stats_.hits;
    entries_.splice(entries_.begin(), entries_, found->second); // 先頭へ移す
    std::memcpy(dst.data(), found->second->plain.data() + skip, dst.size());
    return true;
}
```

キャッシュの中への参照を返さず、呼び出し側のメモリへ写します。参照を返すと、次に何かを入れたときに無効になるかもしれず、使う側が気を付け続けることになります。

`splice`は、要素のコピーも確保もせずに、リストの中で要素をつなぎ替えます。

### 段階2：入れる

`code/ch32/src/chunk_cache.cpp`（抜粋）：

```cpp
void ChunkCache::insert(ChunkKey key, ByteSpan plain) {
    if (plain.size() > budget_ || index_.contains(id_of(key))) {
        return;
    }
    std::vector<std::byte> reused;
    while (stats_.used + plain.size() > budget_) {
        Entry& oldest = entries_.back();
        stats_.used -= oldest.plain.size();
        index_.erase(oldest.id);
        reused = std::move(oldest.plain); // 捨てるもののメモリを、次に使う
        entries_.pop_back();
    }
    reused.assign(plain.begin(), plain.end());
    entries_.push_front({id_of(key), std::move(reused)});
    index_.emplace(id_of(key), entries_.begin());
    stats_.used += plain.size();
}
```

捨てるチャンクのメモリは、新しいチャンクのために使い回します。予算いっぱいまで埋まった後は、展開した中身のためのメモリの確保がほとんど起きなくなります。

### 段階3：アーカイブにつなぐ

チャンクは、アーカイブの番号とチャンクの番号の組で区別します。アーカイブの番号は、マウントのたびに新しくします。パッチで差し替えた後に、古いアーカイブの中身が見えることはありません。

`code/ch32/src/archive_fs.cpp`（抜粋）：

```cpp
Status ArchiveFs::read_chunk(std::size_t index, std::size_t plain_size, std::size_t skip,
                             MutableByteSpan dst, Scratch& scratch) const {
    const ChunkRecord& chunk = chunks_[index];
    if (chunk.stored_size == plain_size) { // 無圧縮。必要な部分だけを、直接読む
        return device_->read_at(chunk.offset + skip, dst);
    }
    const ChunkKey key{cache_id_, static_cast<std::uint32_t>(index)};
    if (cache_ && cache_->read(key, skip, dst)) {
        return {};
    }
    const bool whole = dst.size() == plain_size;
    const MutableByteSpan work = scratch.get(chunk.stored_size + (whole ? 0 : plain_size));
    const MutableByteSpan packed = work.first(chunk.stored_size);
    HAKO_TRY(device_->read_at(chunk.offset, packed));
    if (whole) {
        lz4_decompress(packed, dst); // 呼び出し側のメモリへ、直接展開する
        return {};
    }
    const MutableByteSpan plain = work.subspan(chunk.stored_size, plain_size);
    lz4_decompress(packed, plain);
    std::memcpy(dst.data(), plain.data() + skip, dst.size());
    if (cache_) {
        cache_->insert(key, plain); // 残りの部分も、すぐに読まれることが多い
    }
    return {};
}
```

キャッシュは`shared_ptr`で受け取ります。複数のアーカイブで1個を分け合えば、予算の合計を1か所で決められます。

## テスト

捨てる順番は、上の表と同じ手順で確かめます。

`code/ch32/tests/chunk_cache_test.cpp`（抜粋）：

```cpp
HAKO_TEST("chunk cache: the least recently used chunk is dropped") {
    ChunkCache cache(300);
    for (std::uint32_t chunk : {1u, 2u, 3u}) {
        cache.insert({1, chunk}, filled(100, static_cast<int>(chunk)));
    }
    CHECK(has(cache, 1)); // 1を使ったので、最も古いのは2
    cache.insert({1, 4}, filled(100, 4));
    CHECK(!has(cache, 2));
    CHECK(has(cache, 1) && has(cache, 3) && has(cache, 4));

    cache.insert({1, 5}, filled(250, 5)); // 予算に収まるまで捨てる
    CHECK(has(cache, 5) && !has(cache, 1) && !has(cache, 3) && !has(cache, 4));
    CHECK_EQ(cache.stats().used, 250u);
    cache.insert({1, 6}, filled(301, 6)); // 入らないもののために、ほかを捨てない
    CHECK(has(cache, 5) && !has(cache, 6));
}
```

もう1つのテストは、キャッシュの有無で結果が変わらないことを、2個のアーカイブから無作為に2,000回読んで確かめます。

```powershell
.\out\msvc\tests\Release\hako-tests.exe "chunk cache"
```

```text
[ ok ] chunk cache: the least recently used chunk is dropped
[ ok ] chunk cache: archives read the same bytes with and without it
2 run, 0 failed
```

## 効果を測る

256 KiBのファイル160個、展開後で40 MiBのアーカイブを、4通りの読み方で読みました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe chunk-cache --rounds 9
```

| 読み方 | キャッシュなし | 256 KiB | 4 MiB | 16 MiB |
|---|---:|---:|---:|---:|
| ファイル全体 | 114.6 µs | 111.4 µs（0%） | 114.0 µs（0%） | 115.4 µs（0%） |
| 4 KiBずつ順に | 24.8 µs | 1.8 µs（94%） | 2.4 µs（94%） | 3.0 µs（94%） |
| よく使う記録 | 27.9 µs | 27.8 µs（5%） | 8.0 µs（76%） | 4.0 µs（92%） |
| 全ファイルを順番に | 29.1 µs | 31.3 µs（0%） | 34.3 µs（0%） | 12.8 µs（75%） |

時間は、読み込み1回あたりの中央値です。この環境のWindowsで、データはOSのページキャッシュに載っています。

- **ファイル全体**：チャンク全体を読むので、キャッシュを使わない。探す費用が加わっても、時間はほぼ変わらない
- **4 KiBずつ順に**：最小の256 KiBで足りる。16回に1回だけ展開する。キャッシュを大きくしても、当たる割合は増えない
- **よく使う記録**：全体の1割のファイルに、読み込みの9割が集まる。4 MiBあれば、その大半が収まる
- **全ファイルを順番に**：LRUの弱点。必要な10 MiBに少しでも足りなければ、1回も当たらない

当たらないときは、キャッシュに入れる手間の分だけ遅くなります。「全ファイルを順番に」の4 MiBでは、29.1マイクロ秒が34.3マイクロ秒になりました。キャッシュを大きくすると、当たったときの時間も少し延びました。CPUのキャッシュに載りきらなくなるためだと考えられます。

## 設計を振り返る

**大きくすればよいわけではありません。** 順に読むだけなら、256 KiBで十分でした。キャッシュに使うメモリは、素材に使えなくなるメモリです。ゲームの読み方を記録し、当たる割合の伸びが止まる所を選んでください。

**LRUのほかの選び方もあります。** 2回使われたものを優先して残す方法は、一度きりの大量の読み込みで、よく使うものが追い出されるのを防ぎます。順番の正確さをあきらめ、使ったかどうかの印だけを付けて巡回する方法は、多くのスレッドから使うときに有利です。

**同じチャンクを同時に2回展開する問題は、まだありません。** 1つのスレッドだけで使っているからです。スレッドを増やすと、2つのスレッドが同時に「ない」と判断し、両方が展開することがあります。結果は正しいので、本書では許します。

残っている制約です。

- 読み込み先のメモリの確保と寿命は、呼び出し側に任せたまま（次章）
- 複数のスレッドから使えない（第34章）
- 次に必要になるチャンクを、先に用意することはできない（第36章）

## 演習

1. **確認**：予算が2個のLRUキャッシュに、1、2、1、3、2、1の順で使いました。当たりは何回ですか。
2. **改造**：無圧縮のチャンクも、4 KiB以下の読み込みならキャッシュに入れるようにしてください。`hot records`のような読み方で、効果を測ってください。
3. **設計**：キャッシュの予算を、ゲームの場面によって変えたいとします。予算を減らす操作は、いつ、どのように行うべきですか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::list::splice](https://en.cppreference.com/w/cpp/container/list/splice)
