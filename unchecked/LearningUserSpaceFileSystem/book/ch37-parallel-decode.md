# 第37章　並列展開とバックプレッシャー

## この章で作るもの

読み込むスレッドと、展開するスレッドを分けます。いくつものチャンクを同時に展開し、その間も次の読み込みを進めます。

読み込みが展開を追い越しすぎて、メモリがあふれないようにする仕組みも加えます。

## 問題：展開の間、保存先が休んでいる

前章までのI/Oスレッドは、読み込みと展開を交互に行います。

```text
I/Oスレッド   [読む][展開する      ][読む][展開する      ][読む]...
保存先        [働く]                [働く]                [働く]
```

展開している間、保存先は何もしていません。第34章のように、I/Oスレッドを増やせば重なりますが、それは「同時に読む数」と「同時に展開する数」を、いつも同じにするということです。

保存先に合った数と、CPUに合った数は違います。ハードディスクなら、同時に読む数は1つがよいでしょう。それでも、展開は8個のコアで進めたいはずです。

## 考え方

### 役割を分ける

```mermaid
flowchart LR
    q1["待っている要求"] --> io["I/Oスレッド"]
    io -->|"圧縮されたデータ"| q2["展開を待つデータ"]
    q2 --> d1["展開スレッド1"]
    q2 --> d2["展開スレッド2"]
    d1 --> done["完了"]
    d2 --> done
```

チャンクは独立して圧縮してあるので、どの順で、どのスレッドが展開しても、結果は同じです。第3章で、64 KiBごとに分けて圧縮すると決めた理由の1つが、これでした。

### 追い越しすぎを防ぐ

保存先が速く、展開が遅いと、読み終えたデータが列にたまっていきます。何もしなければ、頼まれた量のすべてが、圧縮されたままメモリに載ります。

そこで、展開を待つデータの合計に上限を付けます。上限に達したら、I/Oスレッドは次を読まずに待ちます。このように、後ろの処理が詰まったことを前の処理に伝えて止める仕組みを、**バックプレッシャー（backpressure）**と呼びます。

使うのは、第33章の`BufferPool`です。予算をそのまま上限に使えます。

### 止まったままにならないか

上限を付けると、「待っているのに、だれも減らしてくれない」状態が起こりえます。1回に読む量が、予算より大きい場合です。

だれも借りていないのに借りられないなら、待っても無駄です。その要求は`over_budget`で失敗させます。

## 実装

`code/ch37`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/streamer.hpp`、`src/streamer.cpp` | 展開スレッドと、待つデータの上限 |
| `tests/streamer_test.cpp`、`bench/decode_threads.*` | テストと測定 |

`StreamerOptions`に、`decode_threads`と`staging`を加えました。`decode_threads`が0なら、前章と同じく、読んだスレッドが展開します。

### 段階1：読んだデータを、展開に回す

`code/ch37/src/streamer.cpp`（抜粋）：

```cpp
void Streamer::read_batch(std::vector<PartRef> batch, Scratch& scratch) {
    const auto part_of = [](const PartRef& ref) -> const Part& {
        return ref.request->parts[ref.index];
    };
    const auto cached = std::ranges::partition(batch, [&](const PartRef& ref) {
        const Part& part = part_of(ref);
        return part.dst.empty() ? !part.piece.cache->contains(part.piece.key)
                                : !read_cached(part.piece, part.dst);
    });
    finish_all(cached, {});
    batch.erase(cached.begin(), cached.end());
    if (batch.empty()) {
        return;
    }
    std::uint64_t begin = ~std::uint64_t{0};
    std::uint64_t end = 0;
    for (const PartRef& ref : batch) {
        const StoredPiece& piece = part_of(ref).piece;
        begin = std::min(begin, piece.offset);
        end = std::max(end, piece.offset + piece.stored_size);
    }
    const auto size = static_cast<std::size_t>(end - begin);
    {
        const std::scoped_lock lock(mutex_);
        ++stats_.reads;
        stats_.read_bytes += size;
    }
    const Part& first = part_of(batch[0]);
    if (batch.size() == 1 && first.piece.stored_size == first.piece.plain_size) {
        finish_all(batch, first.piece.device->read_at(begin, first.dst)); // 写さずに、直接読む
        return;
    }
    const auto buffer = wait_for_staging(size);
    if (!buffer) {
        finish_all(batch, fail(buffer.error()));
        return;
    }
    if (const Status status = first.piece.device->read_at(begin, (*buffer)->bytes()); !status) {
        finish_all(batch, status);
        return;
    }
    std::vector<DecodeJob> jobs;
    for (const PartRef& ref : batch) {
        jobs.push_back({ref, *buffer, static_cast<std::size_t>(part_of(ref).piece.offset - begin)});
    }
    if (options_.decode_threads == 0) {
        for (const DecodeJob& job : jobs) {
            unpack(job, scratch);
        }
        finish_all(batch, {});
        return;
    }
    {
        const std::scoped_lock lock(mutex_);
        for (DecodeJob& job : jobs) {
            decode_jobs_.emplace(job.ref.request->rank, std::move(job));
        }
    }
    decode_added_.notify_all();
}
```

1回の要求で読んだデータには、いくつもの部分が入っています。それぞれを別のスレッドが展開するので、メモリは`shared_ptr<Buffer>`で分け合います。最後の1個が終わると、プールに返ります。

`std::ranges::partition`は、条件に合うものを前に集め、合わないものの範囲を返します。ここでは、キャッシュで済んだものが後ろに集まります。

### 段階2：待つ

`code/ch37/src/streamer.cpp`（抜粋）：

```cpp
Result<std::shared_ptr<Buffer>> Streamer::wait_for_staging(std::size_t size) {
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        const bool unused = staging_.lent() == 0; // 借りる前に見る。返すほうは、ロックを待たない
        if (auto buffer = staging_.acquire(size)) {
            return std::make_shared<Buffer>(std::move(*buffer));
        }
        if (unused) {
            return fail(Error::over_budget); // 待っても、入る見込みがない
        }
        staging_freed_.wait(lock);
    }
    return fail(Error::canceled);
}
```

だれも借りていないことを、借りる**前に**調べている点に注意してください。最初に書いたコードは、`acquire`に失敗してから調べていました。すると、失敗した直後に、ほかのスレッドがメモリを返すことがあります。待てば借りられるのに、「だれも借りていないから、見込みがない」と判断してしまいます。この間違いは、テストを何度も実行するうちに、まれに失敗するという形で見つかりました。

借りる処理は、いつも`mutex_`を持って行います。調べてから借りるまでの間に、ほかのスレッドが新しく借りることはありません。

### 段階3：展開する

`code/ch37/src/streamer.cpp`（抜粋）：

```cpp
void Streamer::run_decoder() {
    Scratch scratch;
    std::unique_lock lock(mutex_);
    while (true) {
        decode_added_.wait(lock, [this] { return stopping_ || !decode_jobs_.empty(); });
        if (stopping_) {
            return;
        }
        DecodeJob job = std::move(decode_jobs_.extract(decode_jobs_.begin()).mapped());
        lock.unlock();
        unpack(job, scratch);
        job.buffer.reset(); // 最後の1つなら、プールに返る
        lock.lock();
        staging_freed_.notify_all();
        finish(*job.ref.request, 1);
    }
}
```

展開を待つ列も、急ぐ順に並べます。急ぎの要求が、先に読んだ大量のデータの後ろで待たされることはありません。

メモリを返してから、`staging_freed_`で知らせます。知らせるときに`mutex_`を持っているので、「待つと決めた直後に知らせが来て、聞き逃す」ことはありません。

## テスト

`code/ch37/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: data waiting for decoding stays within the budget") {
    hako::MemoryFs source;
    std::vector<hako::VPath> paths;
    const auto data = bench::make_content(bench::Content::mesh, 100'000, 1);
    for (std::size_t i = 0; i < 40; ++i) {
        paths.push_back(hako::VPath::parse(std::format("{:02}", i)).value());
        auto changed = data;
        changed[i] = static_cast<std::byte>(i); // 重複排除されないようにする
        CHECK(source.write_file(paths.back(), changed).has_value());
    }
    const auto device = std::make_shared<hako::MemoryDevice>();
    CHECK(hako::pack(source, paths, *device).has_value());
    hako::Vfs vfs(hako::ArchiveFs::mount(device).value());
    struct Setting {
        std::size_t decode_threads;
        std::size_t staging;
    };
    for (const Setting now : {Setting{2, 64 << 10}, {2, 256 << 10}, {0, 64 << 10}}) {
        const std::size_t staging = now.staging;
        Streamer streamer(vfs, {.threads = 2,
                                .decode_threads = now.decode_threads,
                                .staging = staging,
                                .max_read = 64 << 10});
        std::vector<std::vector<std::byte>> results(paths.size(),
                                                    std::vector<std::byte>(data.size()));
        for (std::size_t i = 0; i < paths.size(); ++i) {
            CHECK(streamer.submit({.file = vfs.open(paths[i]).value(), .dst = results[i]})
                      .has_value());
        }
        streamer.wait_all();
        CHECK(streamer.stats().staging_peak <= staging);
        for (std::size_t i = 0; i < paths.size(); ++i) {
            CHECK(std::ranges::equal(std::span(results[i]).subspan(100),
                                     std::span(data).subspan(100)));
        }
    }
    // 1個のチャンクも入らない予算では、待ち続けずに失敗する
    Streamer tiny(vfs, {.staging = 4096});
    std::vector<std::byte> dst(data.size());
    Receiver receiver;
    CHECK(tiny.submit({.file = vfs.open(paths[0]).value(),
                       .dst = dst,
                       .on_complete = &Receiver::receive,
                       .user = &receiver})
              .has_value());
    tiny.wait_all();
    CHECK(receiver.result && receiver.result->bytes.error() == Error::over_budget);
}
```

第34章の「すべての種類のファイルシステムから読む」テストも、展開スレッドの数を変えながら実行するようにしました。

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
[ ok ] streamer: data waiting for decoding stays within the budget
9 run, 0 failed
```

この章でも、WSL2のThreadSanitizerで、問題の報告がないことを確かめました。

## 効果を測る

第34章と同じ、256 KiBのファイル256個を読みました。I/Oスレッドは1個、まとめて読む大きさは256 KiBまでです。

```powershell
.\out\msvc\bench\Release\hako-bench.exe decode-threads --rounds 9
```

| storage | decode threads | staging limit | staging peak | all done ms | min | max |
|---|---:|---:|---:|---:|---:|---:|
| file | 0 | 8192 KiB | 256 KiB | 31.1 | 30.8 | 31.5 |
| file | 1 | 8192 KiB | 1024 KiB | 16.0 | 15.8 | 16.5 |
| file | 2 | 8192 KiB | 512 KiB | 16.3 | 16.1 | 16.9 |
| file | 4 | 8192 KiB | 512 KiB | 16.7 | 16.5 | 16.9 |
| file | 8 | 8192 KiB | 512 KiB | 17.8 | 17.1 | 18.6 |
| memory | 0 | 8192 KiB | 256 KiB | 17.4 | 17.3 | 17.5 |
| memory | 1 | 8192 KiB | 8192 KiB | 16.7 | 16.5 | 17.0 |
| memory | 2 | 8192 KiB | 8192 KiB | 8.5 | 8.4 | 8.7 |
| memory | 4 | 8192 KiB | 6912 KiB | 4.5 | 4.4 | 4.7 |
| memory | 8 | 8192 KiB | 1024 KiB | 4.4 | 3.9 | 4.7 |
| memory | 4 | 512 KiB | 512 KiB | 4.6 | 4.4 | 4.8 |
| memory | 4 | 1024 KiB | 1024 KiB | 4.4 | 4.3 | 4.5 |
| memory | 4 | 2048 KiB | 2048 KiB | 4.4 | 4.3 | 4.6 |
| memory | 4 | 65536 KiB | 6656 KiB | 4.5 | 4.3 | 4.7 |

この環境のWindowsでの中央値です。データはページキャッシュに載っています。

**ファイルから読む場合（`file`）は、展開を別のスレッドに移すだけで、時間がほぼ半分になりました。** 31.1ミリ秒が16.0ミリ秒です。読んでいる間に、前の分を展開できるからです。展開スレッドを増やしても、それ以上は速くなりません。1個のI/Oスレッドで読む時間が、限界になっています。

**保存先がメモリのとき（`memory`）は、展開が限界です。** 読み込みがほとんど待たずに終わる、とても速い保存先の代わりと考えてください。展開スレッドを1個、2個、4個と増やすと、16.7、8.5、4.5ミリ秒と、ほぼ反比例して短くなります。8個にしても、4個とほとんど変わりません。`staging peak`が1 MiBまで下がっているので、今度は、展開スレッドがデータの到着を待っています。

**`staging`の上限は、512 KiBでも足りました。** 512 KiBから64 MiBまで変えても、時間は4.4〜4.6ミリ秒です。上限を大きくしても、待っているデータが増えるだけです。

## 設計を振り返る

**スレッドの数は、ゲーム全体で決めます。** この測定では、ほかに何も動いていません。実際には、描画、物理計算、音声のスレッドがCPUを取り合います。展開に使えるのは、余っているコアだけです。

**ゲームのジョブシステムに任せる方法もあります。** 多くのゲームは、細かい仕事を各コアに割り振る仕組みを持っています。`Streamer`が自分でスレッドを作る代わりに、「展開の仕事を渡す関数」を受け取る形にすれば、そこに乗せられます。ゲームから見た`Streamer`の使い方は変わりません。

**展開がいらないデータは、この仕組みを素通りします。** 無圧縮で、まとめる相手もいない部分は、行き先へ直接読みます。

**GPUに展開させる方法もあります。** 読んだデータをCPUに触らせず、GPUのメモリへ送って展開します。付録Dで紹介します。

残っている制約です。

- 終わった要求が一度に届くと、`poll`の中の処理が長くなる（次章）

## 演習

1. **確認**：展開スレッドが4個、読み込みが毎秒4 GB、展開が1スレッドで毎秒0.5 GB（圧縮された側の量）です。どちらが先に詰まりますか。`staging`を大きくすると、全体は速くなりますか。
2. **改造**：展開スレッドが仕事を待っていた時間と、I/Oスレッドが`staging`の空きを待っていた時間を、`StreamerStats`に加えてください。
3. **設計**：展開を待つデータではなく、展開した後のデータに上限を付けるべきなのは、どんな場合ですか。

解答例は[付録E](appendix-e.md)にあります。
