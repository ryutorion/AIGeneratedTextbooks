# 第38章　ゲームループに組み込む

## この章で作るもの

`poll`に、使ってよい時間を渡せるようにします。そのうえで、毎秒60回の画面更新の中で素材を読み続けたとき、更新の時間がどれだけ乱れるかを測ります。

第6部の目標は、「読み込みながら、画面を止めない」ことでした。その成果を確かめる章です。

## 問題：平均が速くても、画面はひっかかる

読み込みは別のスレッドに移りました。しかし、読み終えた素材は、ゲームのスレッドで受け取ります。

受け取った後には、たいてい仕事があります。描画用のメモリに登録したり、部品どうしをつないだりする処理です。1個につき0.3ミリ秒でも、40個が一度に届けば12ミリ秒になります。毎秒60回の更新では、1回に使える時間は16.7ミリ秒しかありません。

ここで、平均を見ても問題は分かりません。60回のうち1回だけ30ミリ秒かかっても、平均はほとんど変わらないからです。遊ぶ人には、その1回が「ひっかかり」として見えます。

## 考え方

### 何を測るか

時間を小さい順に並べて、3つの値を見ます。

- **中央値**：ふだんの速さ
- **99パーセンタイル**：100回のうち99回が収まる時間
- **最大**：いちばん悪かった1回

加えて、16.7ミリ秒を超えた回数を数えます。ここでは、画面の更新1回分の処理を**フレーム（frame）**と呼びます。

### 時間で区切る

1回の`poll`で、全部を受け取る必要はありません。残りは、次のフレームに回せます。

「1回に3個まで」と個数で区切ると、1個の処理が重いときに守れません。時間で区切れば、重さが変わっても対応できます。

```mermaid
flowchart LR
    a["完了を1個知らせる"] --> b{"予算を使い切ったか"}
    b -->|まだ| a
    b -->|使い切った| c["残りは次のフレームへ"]
```

守れるのは、「予算を超えたら、次を始めない」ところまでです。始めた1個が10ミリ秒かかれば、その分は超えます。**1個ずつの処理を短く保つのは、ゲームの側の責任です。**

予算がどれほど短くても、1個は進めます。1個も進まないと、永久に終わらないからです。

## 実装

`code/ch38`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/streamer.hpp`、`src/streamer.cpp` | `poll`に予算を渡す |
| `tests/streamer_test.cpp`、`bench/frame_time.*` | テストと測定 |

`code/ch38/src/streamer.cpp`（抜粋）：

```cpp
std::size_t Streamer::poll(Clock::duration budget) {
    const auto start = Clock::now();
    {
        const std::scoped_lock lock(mutex_);
        notifying_.insert(notifying_.end(), std::move_iterator(done_.begin()),
                          std::move_iterator(done_.end()));
        done_.clear();
    }
    std::size_t count = 0;
    while (!notifying_.empty() && (count == 0 || Clock::now() - start < budget)) {
        const std::shared_ptr<Request> done = std::move(notifying_.front());
        notifying_.pop_front();
        --unnotified_;
        ++count;
        if (done->request.on_complete) { // ロックを持たずに呼ぶ
            done->request.on_complete(done->request.user, {done->rank.id, done->bytes});
        }
    }
    return count;
}
```

I/Oスレッドから受け取った完了は、`notifying_`に移します。これは`poll`を呼ぶスレッドだけが触るので、残りを知らせるときにロックは要りません。

ゲームからは、次のように使います。

`code/ch38/bench/frame_time.cpp`（抜粋）：

```cpp
        if (mode != Mode::in_frame) {
            streamer.poll(mode == Mode::limited_poll ? hako::Clock::duration(microseconds(1'000))
                                                     : hako::Clock::duration::max());
        }
```

## テスト

`code/ch38/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: poll leaves the rest when the budget is used up") {
    struct Slow {
        int count = 0;
        static void work(void* user, const ReadResult&) {
            ++static_cast<Slow*>(user)->count;
            const auto end = hako::Clock::now() + std::chrono::milliseconds(2);
            while (hako::Clock::now() < end) {
            }
        }
    };
    const auto fs = std::make_shared<hako::MemoryFs>();
    CHECK(fs->write_file(file_a, bytes("x")).has_value());
    hako::Vfs vfs(fs);
    Streamer streamer(vfs);
    const auto file = vfs.open("a").value();
    std::array<std::byte, 1> dst{};
    Slow slow;
    for (int i = 0; i < 5; ++i) {
        CHECK(streamer.submit({.file = file, .dst = dst, .on_complete = &Slow::work, .user = &slow})
                  .has_value());
    }
    while (streamer.poll(std::chrono::microseconds(1)) == 0) {
        std::this_thread::yield();
    }
    CHECK_EQ(slow.count, 1); // 予算を超えても、1個は進む
    streamer.wait_all();
    CHECK_EQ(slow.count, 5);
    CHECK_EQ(streamer.poll(), 0u);
}
```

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
[ ok ] streamer: poll leaves the rest when the budget is used up
10 run, 0 failed
```

## 効果を測る

次の条件で、600フレーム、約10秒間を動かしました。

- ゲームの処理の代わりに、毎回5ミリ秒を使う
- 1秒ごとに次の部屋へ移り、256 KiBの素材を40個読む
- 素材が1個届くたびに、0.3ミリ秒の登録処理をする
- 保存先は、要求1回ごとに0.5ミリ秒かかるものを真似る。測定用に、待ち時間を加えたもの

```powershell
.\out\msvc\bench\Release\hako-bench.exe frame-time
```

| 読み込み方 | 中央値 | 99パーセンタイル | 最大 | 16.7 msを超えた回数 | 部屋がそろうまで |
|---|---:|---:|---:|---:|---:|
| フレームの中で読む | 5.0 ms | 102.9 ms | 103.2 ms | 600回中10回 | 98 ms |
| `Streamer`、予算なし | 5.0 ms | 17.0 ms | 17.0 ms | 600回中10回 | 29 ms |
| `Streamer`、予算1 ms | 5.0 ms | 6.2 ms | 6.9 ms | 0回 | 168 ms |

この環境のWindowsでの結果です。

中央値は、3つとも同じです。平均や中央値だけを見ていたら、違いに気づけません。

フレームの中で読むと、部屋を移るたびに画面が約0.1秒止まります。`Streamer`に移すと17ミリ秒まで縮みましたが、登録の処理が一度に届くため、まだ1秒に1回、間に合わないフレームが出ます。予算を付けると、最大でも6.9ミリ秒に収まりました。

部屋の全部がそろうまでの時間は、予算を付けたほうが長くなります。**ひっかかりをなくすことと、早くそろえることは、引き換えの関係にあります。** 扉の前に来たときに読み始め、開くまでに終わらせる、といったゲームの側の工夫が、最後に効きます。

## 設計を振り返る

**予算は、余った時間から決めると無駄がありません。** この章では1ミリ秒に固定しました。そのフレームの処理が早く終わったなら、残りの時間を`poll`に渡せます。読み込み画面なら、制限なしで構いません。

**登録の処理も、別のスレッドへ移せることがあります。** 最近の描画のAPIには、描画と別のスレッドからデータを送れるものがあります。移せる仕事は、移すほうが確実です。

**60 fpsの測定を、100 fpsの画面でそのまま使えません。** 1回に使える時間が短くなれば、同じ予算でも超えます。目標にする更新の回数を決めてから、測ってください。

**読み込み以外の原因もあります。** メモリの確保、最初の描画で行われる準備、ほかのプログラムの動作でも、最大値は大きくなります。読み込みを止めて同じ測定をすると、読み込みのせいかどうかが分かります。

## 演習

1. **確認**：完了の処理に0.4ミリ秒かかるものが10個届いています。予算を1ミリ秒にすると、1回の`poll`で何個進みますか。全部が終わるまで何フレームかかりますか。
2. **改造**：`poll`の中で、`urgent`の要求の完了を先に知らせるようにしてください。
3. **設計**：部屋を移る0.5秒前に、行き先が分かるとします。優先度、期限、先読み、予算を、どう組み合わせますか。

解答例は[付録E](appendix-e.md)にあります。
