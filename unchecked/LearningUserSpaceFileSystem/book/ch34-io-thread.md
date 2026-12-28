# 第34章　I/Oスレッド

## この章で作るもの

読み込みを頼んだら、待たずに戻る`Streamer`を作ります。読み込みは別のスレッドで行い、終わったことは、ゲームの都合のよいときに受け取ります。

そのために、これまで「1つのスレッドからだけ使える」としてきた部品を、同時に使えるようにします。

## 問題：読んでいる間、画面が止まる

`Vfs::read`は、読み終えるまで戻りません。毎秒60回画面を描くゲームでは、1回に使える時間は約16.7ミリ秒です。

この章の測定では、圧縮した64 MiBを読んで展開するのに、約30ミリ秒かかりました。地図を切り替えるときに、ゲームのスレッドで読めば、画面は2回分止まります。しかもこれは、データがOSのページキャッシュに載っている、最も速い場合の値です。

本当にドライブから読むときは、もっとかかります。しかも、かかる時間は毎回違います。ほかのプログラムがドライブを使っていれば、小さな読み込みが数十ミリ秒かかることもあります。

速くするだけでは、この問題はなくなりません。**待つ場所を、画面を描くスレッドの外に移す必要があります。**

## 考え方

### 要求と完了

```mermaid
sequenceDiagram
    participant G as ゲームのスレッド
    participant Q as 待ち行列
    participant W as I/Oスレッド
    G->>Q: submit（どこを、どこへ）
    Note over G: 画面を描き続ける
    W->>Q: 要求を1個取る
    Note over W: 読み込みと展開
    W->>Q: 完了を置く
    G->>Q: poll
    Q-->>G: 終わったものを知らせる
```

`submit`は、要求を待ち行列に入れるだけです。`poll`は、終わったものを受け取り、頼んだときに渡された関数を呼びます。

**完了の関数を、I/Oスレッドから直接呼ばない**のが大事な点です。直接呼ぶと、ゲームのデータがいつ書き換わるか分からなくなり、触るもの全部にロックが必要になります。`poll`の中で呼べば、いつもゲームのスレッドで動きます。

### 待ち行列と条件変数

待ち行列は、2つのスレッドから触るので、`std::mutex`で守ります。

空の待ち行列を、I/Oスレッドが何度も見に行くと、CPUを無駄に使います。要求が入るまで眠らせるために、`std::condition_variable`を使います。`wait`は、眠っている間だけロックを手放し、起きたときに取り直します。

読み込みと展開の間は、ロックを持ちません。持ったままだと、その間`submit`が待たされ、別のスレッドにした意味がなくなります。

### だれが、どのスレッドから使えるか

これまでの部品を見直し、扱いを2つに分けます。

| 部品 | 扱い | 方法 |
|---|---|---|
| `Vfs` | 1つのスレッドだけ | 変えない |
| 各`FileSystem` | 同時に使える | 書き換わる部分だけを`mutex`で守る |
| `ArchiveFs`、`PatchedFs` | 同時に使える | 書き換わる部分がないので、変更なし |
| `ChunkCache`、`BufferPool` | 同時に使える | `mutex`で守る |
| 保存先 | 種類による | 同時に読めないものは、順番に読ませる |

`Vfs`までロックで守る必要はありません。ハンドルから実体への変換を、`submit`の中で済ませるからです。I/Oスレッドは、`Vfs`に触りません。

第16章で、`ArchiveFs`の`open`が何も覚えないようにしたことが、ここで効きます。書き換わるものがなければ、守る必要もありません。

### 開いているファイルの寿命

読んでいる途中のファイルを、ゲームが閉じたらどうなるでしょうか。

ファイルの実体を`OpenFile`という型にし、`shared_ptr`で分け合うことにします。`Vfs`の表と、待っている要求の両方が持ちます。最後の1つがなくなったときに、初めて閉じます。`Vfs::unmount`で取り外したファイルシステムも、同じ理由で、読み終わるまで生き残ります。

## 実装

`code/ch34`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/streamer.hpp`、`src/streamer.cpp` | `Streamer` |
| `include/hako/concurrent_device.hpp`、`src/concurrent_device.cpp` | 同時に読める保存先 |
| `include/hako/vfs.hpp`、`src/vfs.cpp` | `OpenFile`と`share` |
| `memory_fs`、`host_dir_fs`、`chunk_cache`、`buffer_pool` | ロックを加える |
| `tests/main.cpp` | テスト機構を、複数のスレッドに対応させる |
| `tests/streamer_test.cpp`、`tests/gate_fs.hpp`、`bench/async_read.*` | テストと測定 |

### 段階1：ファイルの実体を分け合う

`code/ch34/include/hako/vfs.hpp`（抜粋）：

```cpp
// 開いているファイルの実体。最後の1つがなくなったときに閉じる
class OpenFile {
public:
    OpenFile(std::shared_ptr<FileSystem> fs, Node node) : fs_(std::move(fs)), node_(node) {}
    ~OpenFile() { fs_->close(node_); }
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;

    // [任意]
    Result<std::size_t> read(std::uint64_t offset, MutableByteSpan dst, Scratch& scratch) {
        return fs_->read(node_, offset, dst, scratch);
    }

private:
    std::shared_ptr<FileSystem> fs_; // unmountされても、閉じるまで残す
    Node node_;
};
```

`Vfs::share`は、ハンドルから`shared_ptr<OpenFile>`を取り出します。

### 段階2：ファイルシステムを、同時に使えるようにする

`MemoryFs`は、表を引く間だけロックを持ちます。中身を写す間は持ちません。

`code/ch34/src/memory_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> MemoryFs::read(Node node, std::uint64_t offset, MutableByteSpan dst, Scratch&) {
    Content content;
    {
        const std::scoped_lock lock(mutex_);
        if (const Content* found = open_.get(node)) {
            content = *found;
        }
    }
    if (!content) {
        return fail(Error::stale_handle);
    }
    const std::vector<std::byte>& bytes = *content; // 写している間は、ロックを持たない
    if (offset >= bytes.size() || dst.empty()) {
        return std::size_t{0};
    }
    const auto begin = static_cast<std::size_t>(offset);
    const std::size_t count = std::min(dst.size(), bytes.size() - begin);
    std::memcpy(dst.data(), bytes.data() + begin, count);
    return count;
}
```

中身は`shared_ptr`で持っているので、写している途中で書き換えられても、古い内容が最後まで残ります。

`HostDirFs`は、`std::ifstream`の位置を動かして読むので、同じファイルを同時には読めません。ファイルごとに`mutex`を持たせ、別のファイルどうしは同時に読めるようにしました。

### 段階3：同時に読めない保存先

`StdFileDevice`は、`std::fstream`を1個だけ持ちます。位置を動かしてから読むので、2つのスレッドが同時に使うと、違う場所を読んでしまいます。

対応は2つ用意しました。

`make_concurrent`は、同時に読めない保存先を、`mutex`で守られた保存先で包みます。`ArchiveFs::mount`が必ず呼ぶので、使う側が忘れることはありません。

もう1つは、同じファイルを何回か開いておく方法です。

`code/ch34/src/concurrent_device.cpp`（抜粋）：

```cpp
Status StdFilePool::read_at(std::uint64_t offset, MutableByteSpan dst) {
    const std::size_t first = next_.fetch_add(1, std::memory_order_relaxed);
    for (std::size_t i = 0; i < count_; ++i) {
        Slot& slot = slots_[(first + i) % count_];
        if (const std::unique_lock lock(slot.mutex, std::try_to_lock); lock) {
            return slot.file->read_at(offset, dst);
        }
    }
    Slot& slot = slots_[first % count_]; // 全部使われていたら、1つを待つ
    const std::scoped_lock lock(slot.mutex);
    return slot.file->read_at(offset, dst);
}
```

空いているものを順に探し、全部使われていれば1つを待ちます。標準C++の範囲で、本当に同時に読む方法はこれだけです。OSの機能を使えば、1回開くだけで済みます（第51章）。

### 段階4：Streamer

`code/ch34/src/streamer.cpp`（抜粋）：

```cpp
Result<RequestId> Streamer::submit(const ReadRequest& request) {
    auto file = vfs_.share(request.file); // 番号から実体への変換は、ここで済ませる
    HAKO_TRY(file);
    const RequestId id{++last_id_};
    ++unfinished_;
    {
        const std::scoped_lock lock(mutex_);
        jobs_.push_back({id, std::move(*file), request});
    }
    work_added_.notify_one();
    return id;
}
```

`code/ch34/src/streamer.cpp`（抜粋）：

```cpp
void Streamer::run_worker() {
    Scratch scratch;
    std::unique_lock lock(mutex_);
    while (true) {
        work_added_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
        if (stopping_) {
            return;
        }
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock(); // 読んでいる間は、ほかのスレッドを止めない
        const auto bytes = job.file->read(job.request.offset, job.request.dst, scratch);
        job.file.reset(); // 最後の1つなら、ここで閉じる
        lock.lock();
        done_.push_back({{job.id, bytes}, job.request});
        job_done_.notify_one();
    }
}
```

`Scratch`は、スレッドごとに1個です。第23章で`read`の引数にしたのは、このためでした。

`code/ch34/src/streamer.cpp`（抜粋）：

```cpp
std::size_t Streamer::poll() {
    std::vector<Completion> batch = std::move(notifying_); // 前回のメモリを使い回す
    batch.clear();
    {
        const std::scoped_lock lock(mutex_);
        std::swap(batch, done_);
    }
    for (const Completion& completion : batch) {
        --unfinished_;
        if (completion.request.on_complete) { // ロックを持たずに呼ぶ
            completion.request.on_complete(completion.request.user, completion.result);
        }
    }
    const std::size_t count = batch.size();
    notifying_ = std::move(batch);
    return count;
}
```

`poll`は、まず完了の一覧を丸ごと取り出し、ロックを手放してから関数を呼びます。呼んだ関数の中で`submit`しても、自分のロックを待って固まることがありません。

## テスト

別のスレッドとの順序を、「100ミリ秒待てば終わっているはず」のように時間に頼って試すと、忙しいパソコンで時々失敗します。

そこで、合図するまで読み込みが終わらないファイルシステムを作りました。

`code/ch34/tests/gate_fs.hpp`（抜粋）：

```cpp
class GateFs : public hako::MemoryFs {
public:
    hako::Result<std::size_t> read(hako::Node node, std::uint64_t offset, hako::MutableByteSpan dst,
                                   hako::Scratch& scratch) override {
        {
            std::unique_lock lock(mutex_);
            ++entered_;
            changed_.notify_all();
            changed_.wait(lock, [this] { return tickets_ > 0; });
            --tickets_;
        }
        return MemoryFs::read(node, offset, dst, scratch);
    }
    // 読み込みを、count個だけ通す
    void let_through(int count) {
        const std::scoped_lock lock(mutex_);
        tickets_ += count;
        changed_.notify_all();
    }
    // 全部でcount個の読み込みが始まるまで待つ
    void wait_entered(int count) {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [&] { return entered_ >= count; });
    }

private:
```

これで、「読み込みが始まったが、まだ終わっていない」状態を確実に作れます。

`code/ch34/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: submit returns before the read finishes") {
    const auto fs = std::make_shared<GateFs>();
    CHECK(fs->write_file(file_a, bytes("hello")).has_value());
    hako::Vfs vfs(fs);
    Streamer streamer(vfs);
    const auto file = vfs.open("a").value();
    std::array<std::byte, 8> dst{};
    Receiver receiver;
    const auto id = streamer.submit({.file = file,
                                     .offset = 1,
                                     .dst = dst,
                                     .on_complete = &Receiver::receive,
                                     .user = &receiver});
    CHECK(id.has_value());
    CHECK(vfs.close(file).has_value()); // 読んでいる途中で閉じても、読み込みは続く
    fs->wait_entered(1);
    CHECK_EQ(streamer.poll(), 0u);
    fs->let_through(1);
    streamer.wait_all();
    REQUIRE(receiver.result.has_value());
    CHECK(receiver.result->id == *id);
    CHECK_EQ(receiver.result->bytes.value(), 4u);
    CHECK(std::ranges::equal(std::span(dst).first(4), bytes("ello")));
    CHECK(streamer.submit({.file = file, .dst = dst}).error() == Error::stale_handle);
}
```

もう1つの大きなテストでは、4つのスレッドで、すべての種類のファイルシステムから無作為に300回ずつ読みます。

```powershell
.\out\msvc\tests\Release\hako-tests.exe streamer:
```

```text
[ ok ] streamer: submit returns before the read finishes
[ ok ] streamer: destroyed while requests are waiting
[ ok ] streamer: a callback can submit the next request
[ ok ] streamer: many threads read every kind of file system
4 run, 0 failed
```

テストが通っても、スレッドの使い方が正しいとは限りません。たまたま順序がよかっただけかもしれないからです。**ThreadSanitizer**を使うと、ロックなしで同じ場所を触っていることを、実行中に見つけられます。WSL2のClang 22で、この章の全テストを動かし、報告がないことを確かめました。

```bash
cmake --preset clang-tsan
cmake --build --preset clang-tsan
ctest --preset clang-tsan
```

第2章で先送りした、テスト機構の対応も済ませました。`CHECK`が別のスレッドから失敗しても、数え間違えたり、表示が混ざったりしません。

## 効果を測る

256 KiBのファイル256個、合わせて64 MiBを、圧縮したアーカイブから読みました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe async-read --rounds 9
```

| 読み方 | 呼び出し側 | 全部が終わるまで | 最小〜最大 |
|---|---:|---:|---:|
| その場で読む | 30.46 ms | 30.5 ms | 30.1〜30.8 |
| スレッド1個 | 0.03 ms | 30.8 ms | 30.3〜31.5 |
| 2個、ファイルを1回開く | 0.03 ms | 23.4 ms | 22.9〜24.8 |
| 4個、ファイルを1回開く | 0.03 ms | 24.5 ms | 24.0〜25.0 |
| 2個、ファイルを2回開く | 0.03 ms | 17.8 ms | 17.3〜18.2 |
| 4個、ファイルを4回開く | 0.03 ms | 10.7 ms | 10.6〜11.4 |
| 8個、ファイルを8回開く | 0.04 ms | 8.9 ms | 7.5〜9.5 |

「呼び出し側」は、全部を頼み終わるまでにゲームのスレッドが使った時間です。この環境のWindowsでの中央値で、データはページキャッシュに載っています。

呼び出し側が止まる時間は、30.46ミリ秒から0.03ミリ秒になりました。256個の要求を列に入れるだけの時間です。

スレッドが1個なら、全部が終わるまでの時間は変わりません。増やすと短くなりますが、ファイルを1回だけ開いた場合は、2個から先で伸びませんでした。保存先を1つずつ順番に使うので、そこで詰まります。スレッドの数だけ開くと、8個で8.9ミリ秒になりました。

## 設計を振り返る

**スレッドを増やす目的は、速さではありません。** この章のいちばんの成果は、呼び出し側が止まらなくなったことです。それはスレッドが1つでも実現できます。

**読み込み用のスレッドと、展開用のスレッドは、分けるほうが自然です。** ドライブを待つスレッドは、CPUをほとんど使いません。展開は、CPUだけを使います。適切な数が違うので、第37章で分けます。

**`Streamer`が先に消えたら、完了は届きません。** 途中の読み込みが終わるのを待ってから消えるので、読み込み先のメモリが壊れることはありません。しかし、完了を前提にした後始末は、自分で行う必要があります。

**ファイルを開く処理は、まだゲームのスレッドで行います。** アーカイブなら、表を1回引くだけなので問題ありません。`HostDirFs`では、OSのファイルを開くので時間がかかります。開発中だけの使い方なので、本書ではこのままにします。

残っている制約です。

- 先に頼んだものから順に処理する。急ぎの要求も後ろに並ぶ（次章）
- 頼んだ後で、取り消せない（次章）
- 1個の要求が、1回以上の保存先への要求になる（第36章）

## 演習

1. **確認**：`run_worker`で、`lock.unlock()`を呼ばずに読み込みを行うと、`submit`はどうなりますか。
2. **改造**：待っている要求の数に上限を付け、超えたら`submit`が`over_budget`を返すようにしてください。
3. **設計**：完了の関数を、I/Oスレッドから直接呼ぶ設計が向いているのは、どんな場合ですか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::condition_variable](https://en.cppreference.com/w/cpp/thread/condition_variable)
- [Clang：ThreadSanitizer](https://clang.llvm.org/docs/ThreadSanitizer.html)
