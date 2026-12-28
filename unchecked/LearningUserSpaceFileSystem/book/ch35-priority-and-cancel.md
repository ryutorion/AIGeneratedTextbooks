# 第35章　優先度とキャンセル

## この章で作るもの

急ぐ要求を先に処理し、要らなくなった要求を取り消せるようにします。

- 3段階の優先度と、期限を指定できる
- 待っている間に、優先度を変えられる
- 取り消しても、完了の知らせは必ず1回届く

## 問題：長い列の、最後に並ぶ

前章の`Streamer`は、頼まれた順に処理します。

遠くの景色のために、256個のファイルを先に頼んでおいたとします。そのとき、遊ぶ人が扉を開けました。すぐ目の前の部屋のデータが必要ですが、要求は257番目に並びます。

実際に測ってみます。256 KiBの要求を256個頼んだ直後に、4 KiBの要求を1個頼み、終わるまでの時間を測りました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe priority --rounds 15
```

| スレッドの数 | 小さな要求の優先度 | 待ち時間 | 最大 |
|---:|---|---:|---:|
| 1 | ほかと同じ | 30.55 ms | 32.26 ms |
| 1 | `urgent` | 0.05 ms | 0.18 ms |
| 2 | ほかと同じ | 18.04 ms | 18.48 ms |
| 2 | `urgent` | 0.06 ms | 0.16 ms |

この環境のWindowsでの結果です。「ほかと同じ」では、前に並んだ256個が終わるまで待ちます。`urgent`が、この章の結果です。すでに始まっていた1個を待つだけで済みます。

逆の場合もあります。景色のデータを頼んだ後で、別の地図へ移動したら、残りの読み込みは全部無駄です。無駄な読み込みの後ろで、新しい地図のデータが待たされます。

## 考え方

### 順番を決める3つの値

| 値 | 意味 |
|---|---|
| 優先度 | `urgent`（今すぐ要る）、`normal`（もうすぐ要る）、`background`（要るかもしれない） |
| 期限 | この時刻までに欲しい。省略すると、期限なし |
| 番号 | 頼んだ順 |

優先度、期限、番号の順に比べ、小さいものから処理します。

期限は、優先度が同じもののあいだで順番を決めるだけです。間に合わなくても、取り消したり、失敗させたりはしません。3秒後に鳴る音と、1秒後に鳴る音では、1秒後のほうを先に読む、という使い方をします。

### 途中の読み込みは止められない

保存先への読み込みを始めたら、標準C++では途中でやめられません。取り消しの扱いは、要求の状態によって変わります。

```mermaid
stateDiagram-v2
    [*] --> 待っている : submit
    待っている --> 読んでいる
    読んでいる --> 終わった
    終わった --> [*] : pollで知らせる
    待っている --> 終わった : cancel（読まずに終わる）
    読んでいる --> 読んでいる : cancel（印を付け、終わるのを待つ）
```

- **待っている**：列から外し、すぐに`canceled`で終わらせる
- **読んでいる**：印だけを付ける。読み終わったら、`canceled`で終わらせる
- **終わった**：何もしない。結果は、もう決まっている

どの場合も、完了の知らせは、ちょうど1回届きます。**読み込み先のメモリを捨ててよいのは、知らせが届いてから**です。`cancel`を呼んだ直後に捨てると、読んでいる途中のデータが、解放されたメモリに書き込まれます。

取り消したら知らせない、という設計にすると、いつメモリを捨ててよいのか分からなくなります。

## 実装

`code/ch35`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/streamer.hpp`、`src/streamer.cpp` | 優先度、期限、`cancel`、`set_priority` |
| `include/hako/error.hpp` | `canceled`を追加 |
| `tests/streamer_test.cpp`、`bench/priority.*` | テストと測定 |

### 段階1：順番の付いた待ち行列

`code/ch35/include/hako/streamer.hpp`（抜粋）：

```cpp
    // 小さいものから処理する。idは増えていくので、最後は頼んだ順になる
    struct Rank {
        Priority priority;
        Clock::time_point deadline;
        RequestId id;
        friend auto operator<=>(const Rank&, const Rank&) = default;
    };
```

`= default`の比較演算子は、メンバーを上から順に比べます。書いた順番が、そのまま処理の順番になります。

待ち行列には、`std::map<Rank, Job>`を使います。先頭が、次に処理するものです。

標準の`std::priority_queue`を使わないのは、途中の要素を取り除けないからです。取り消しと優先度の変更には、番号から探して外す操作が必要です。番号から`Rank`を引く表を、もう1つ用意しました。

### 段階2：取り消す

`code/ch35/src/streamer.cpp`（抜粋）：

```cpp
void Streamer::cancel(RequestId id) {
    const std::scoped_lock lock(mutex_);
    if (const auto waiting = ranks_.extract(id)) {
        const auto job = jobs_.extract(waiting.mapped());
        done_.push_back({{id, fail(Error::canceled)}, job.mapped().request});
    } else if (const auto reading = reading_.find(id); reading != reading_.end()) {
        reading->second = true;
    }
}
```

`extract`は、要素を木から外し、そのまま持ち出す関数です。

読んでいる途中のものは`reading_`に載っているので、印を付けるだけです。I/Oスレッドは、読み終わった後でこの印を見ます。

### 段階3：優先度を変える

`code/ch35/src/streamer.cpp`（抜粋）：

```cpp
void Streamer::set_priority(RequestId id, Priority priority) {
    const std::scoped_lock lock(mutex_);
    const auto found = ranks_.find(id);
    if (found == ranks_.end()) {
        return;
    }
    auto job = jobs_.extract(found->second);
    found->second.priority = priority;
    job.key() = found->second; // ノードごと移すので、確保はない
    jobs_.insert(std::move(job));
}
```

遠くにあったものが近づいてきたら、`background`から`normal`へ上げます。取り消して頼み直すより簡単です。

## テスト

前章の`GateFs`で最初の1個を止めておき、その間に、順番のばらばらな要求を並べます。

`code/ch35/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: priority, then deadline, then order") {
    using enum hako::Priority;
    OrderTest test;
    const auto soon = hako::Clock::now();
    test.submit("background", background);
    test.submit("normal1");
    test.submit("normal2");
    test.submit("later", normal, soon + std::chrono::seconds(2));
    test.submit("sooner", normal, soon + std::chrono::seconds(1));
    test.submit("urgent", urgent);
    const auto promoted = test.submit("promoted", background);
    test.streamer.set_priority(promoted, urgent);
    CHECK_EQ(test.finish(), "first urgent promoted sooner later normal1 normal2 background ");
}
```

`code/ch35/tests/streamer_test.cpp`（抜粋）：

```cpp
HAKO_TEST("streamer: a canceled request completes exactly once") {
    OrderTest test;
    test.submit("a");
    const auto b = test.submit("b");
    test.submit("c");
    test.streamer.cancel(b);
    test.streamer.cancel(b);
    test.streamer.cancel({999});
    CHECK_EQ(test.streamer.poll(), 1u); // 読まずに済んだものは、すぐに届く
    CHECK_EQ(test.log, "b(canceled) ");
    test.streamer.cancel(test.first); // 読んでいる途中のものは、終わってから届く
    CHECK_EQ(test.streamer.poll(), 0u);
    CHECK_EQ(test.finish(), "b(canceled) first(canceled) a c ");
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
6 run, 0 failed
```

この章でも、WSL2のThreadSanitizerで、問題の報告がないことを確かめました。

## 設計を振り返る

**急ぐ要求が続くと、`background`はいつまでも進みません。** 本書では、それを受け入れます。急ぐものが尽きないなら、そもそもドライブの速さが足りていないからです。必ず少しずつ進めたいなら、待った時間に応じて優先度を上げる方法があります。

**`urgent`は、少ないほど役に立ちます。** 全部を`urgent`にすれば、前章と同じ頼んだ順に戻ります。目の前で必要なものだけに使ってください。

**始まった読み込みは、追い越せません。** 大きな要求を読んでいる最中に`urgent`が来たら、その1個が終わるのを待ちます。待ち時間の最大は、1個の要求の大きさで決まります。次章で、要求をチャンクごとの部分に分けると、待ち時間はさらに短くなります。

**本当の処理の順番は、OSとドライブも決めています。** 複数のスレッドから同時に頼むと、ドライブは都合のよい順に並べ替えます。`Streamer`が決めるのは、頼む順番です。

## 演習

1. **確認**：1つのスレッドが要求Aを読んでいます。待っているのは、B（`normal`、期限なし）、C（`normal`、1秒後）、D（`urgent`、期限なし）です。Aを取り消し、Bを`urgent`に変えました。完了の知らせが届く順番は何ですか。
2. **改造**：ある範囲の番号の要求を、まとめて取り消す`cancel_all`を作ってください。地図を離れるときに使います。
3. **設計**：音楽の流し込みは、途切れてはいけません。期限を過ぎた要求が出始めたことを、ゲームにどう知らせますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::map::extract](https://en.cppreference.com/w/cpp/container/map/extract)
