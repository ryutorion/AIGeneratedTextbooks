# 第39章　コルーチンで順番に書く

## この章で作るもの

「一覧を読み、そこに書かれたファイルを全部読み、組み立てる」という処理を、上から下へ順に書けるようにします。待っている間、ゲームは止まりません。

C++20の**コルーチン（coroutine）**を使い、`Streamer`の完了を`co_await`で待てるようにします。

## 問題：処理が、ばらばらに散らばる

第34章のテストに、1文字ずつ読んでつなげる処理がありました。

`code/ch39/tests/streamer_test.cpp`（抜粋）：

```cpp
    struct Chain {
        Streamer& streamer;
        hako::FileHandle file;
        std::array<std::byte, 1> dst{};
        std::string text{};
        static void next(void* user, const ReadResult& result) {
            auto& self = *static_cast<Chain*>(user);
            if (result.bytes.value() == 0) {
                return;
            }
            self.text += static_cast<char>(self.dst[0]);
            self.read();
        }
        void read() {
            CHECK(streamer
                      .submit({.file = file,
                               .offset = text.size(),
                               .dst = dst,
                               .on_complete = &Chain::next,
                               .user = this})
                      .has_value());
        }
    };
```

やりたいことは「終わりまで繰り返し読む」だけです。ところが、処理は`read`と`next`に分かれ、途中の状態は`Chain`のメンバーに置かれています。`for`も`while`も使えません。

失敗したときの後始末、複数のファイルの待ち合わせ、途中の分岐が加わると、流れを追うのはもっと難しくなります。

コルーチンなら、同じ処理をこう書けます。

`code/ch39/tests/task_test.cpp`（抜粋）：

```cpp
// 1文字ずつ、ファイルの終わりまで読む
Task<> read_letters(World& world, std::string& text) {
    const auto file = world.vfs.open("letters").value();
    std::array<std::byte, 1> letter{};
    while (true) {
        const auto count = co_await hako::async_read(
            world.streamer, {.file = file, .offset = text.size(), .dst = letter});
        if (count.value() == 0) {
            break;
        }
        text += static_cast<char>(letter[0]);
    }
    CHECK(world.vfs.close(file).has_value());
}
```

## 考え方

### 途中で止まり、後で続きから動く関数

普通の関数は、呼ばれたら最後まで動きます。コルーチンは、`co_await`の所で止まり、呼び出し元へ戻れます。後で続きから動かすと、変数の値も、`while`の中のどこにいたかも、そのまま残っています。

そのために、コンパイラーは、変数や現在の位置をまとめた**コルーチンフレーム（coroutine frame）**を、ヒープに作ります。描画の1回分を表す「フレーム」とは、別のものです。

```mermaid
sequenceDiagram
    participant G as ゲームループ
    participant C as コルーチン
    participant S as Streamer
    G->>C: 始める
    C->>S: co_await（submit）
    C-->>G: 止まって、戻る
    Note over G: 画面を描く
    G->>S: poll
    S->>C: 完了。続きから動かす
    C->>S: 次のco_await
    C-->>S: 止まって、戻る
    S-->>G: pollから戻る
```

**スレッドは増えていません。** コルーチンは、いつも`poll`を呼んだスレッドで動きます。変数をロックで守る必要はありません。

### 標準が用意するもの、しないもの

C++20が決めているのは、止まる、動かすという仕組みだけです。C++23の標準ライブラリにも、読み込みを待つための型はありません。自分で2種類の部品を作ります。

- **戻り値の型**（`Task`）：コルーチンを持ち、`co_await`されたら始める
- **待てるもの**（`ReadAwaiter`）：止まる前に`submit`し、完了したら続きを動かす

待てるものは、3つの関数を持つ型です。

| 関数 | 役割 |
|---|---|
| `await_ready` | `true`を返すと、止まらずに進む |
| `await_suspend` | 止まった直後に呼ばれる。後で続きを動かすための、取っ手を受け取る |
| `await_resume` | 続きに進むときに呼ばれる。戻り値が、`co_await`の値になる |

## 実装

`code/ch39`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/task.hpp` | `Task`と`TaskGroup` |
| `include/hako/async_read.hpp`、`src/async_read.cpp` | `Streamer`との接続と、ファイル全体の読み込み |
| `tests/task_test.cpp` | テスト |

`Streamer`は変えていません。完了の関数を呼ぶ仕組みの上に、そのまま載せられます。

### 段階1：読み込みを待つ

`code/ch39/include/hako/async_read.hpp`（抜粋）：

```cpp
class ReadAwaiter {
public:
    ReadAwaiter(Streamer& streamer, const ReadRequest& request)
        : streamer_(streamer), request_(request) {}

    bool await_ready() const noexcept { return false; }

    // falseを返すと、待たずに続きへ進む
    bool await_suspend(std::coroutine_handle<> waiter) {
        waiter_ = waiter;
        request_.user = this;
        request_.on_complete = [](void* user, const ReadResult& result) {
            auto& self = *static_cast<ReadAwaiter*>(user);
            self.bytes_ = result.bytes;
            self.waiter_.resume(); // この先で、selfは消えているかもしれない
        };
        const auto id = streamer_.submit(request_);
        if (!id) {
            bytes_ = fail(id.error());
        }
        return id.has_value();
    }

    Result<std::size_t> await_resume() const { return bytes_; }

private:
    Streamer& streamer_;
    ReadRequest request_; // on_completeとuserは、ここで決める
    std::coroutine_handle<> waiter_ = nullptr;
    Result<std::size_t> bytes_ = std::size_t{0};
};
```

`ReadAwaiter`は、待っている間、コルーチンフレームの中に置かれます。完了の関数に`this`を渡せるのは、そのためです。

`submit`に失敗したときは、`false`を返して、止まらずに続きへ進みます。

### 段階2：Task

`code/ch39/include/hako/task.hpp`（抜粋）：

```cpp
// co_awaitすると始まり、終わるまで待つ。[単一] pollを呼ぶスレッドで動く。
// 読み込みを待っている途中で破棄してはいけない
template <class T = void>
class [[nodiscard]] Task {
public:
    struct promise_type : PromiseResult<T> {
        Task get_return_object() {
            return Task(std::coroutine_handle<promise_type>::from_promise(*this));
        }
    };

    Task(Task&& other) noexcept : coroutine_(std::exchange(other.coroutine_, nullptr)) {}
    Task& operator=(Task&&) = delete;
    ~Task() {
        if (coroutine_) {
            coroutine_.destroy();
        }
    }

    auto operator co_await() && noexcept {
        struct Awaiter {
            std::coroutine_handle<promise_type> coroutine;
            bool await_ready() const noexcept { return false; }
            std::coroutine_handle<> await_suspend(std::coroutine_handle<> waiter) noexcept {
                coroutine.promise().waiter = waiter;
                return coroutine;
            }
            T await_resume() { return coroutine.promise().take(); }
        };
        return Awaiter{coroutine_};
    }

private:
    explicit Task(std::coroutine_handle<promise_type> coroutine) : coroutine_(coroutine) {}
    std::coroutine_handle<promise_type> coroutine_;
};
```

`Task`は、作っただけでは動きません。`co_await`されて初めて始まります。始める前に捨てても、何も起きません。

終わったときは、待っていた側へ直接移ります。

`code/ch39/include/hako/task.hpp`（抜粋）：

```cpp
// 待ち終わったら、待っていた側のコルーチンへ直接移る
struct FinalAwaiter {
    bool await_ready() const noexcept { return false; }
    template <class Promise>
    std::coroutine_handle<> await_suspend(std::coroutine_handle<Promise> finished) noexcept {
        return finished.promise().waiter;
    }
    void await_resume() const noexcept {}
};
```

`await_suspend`が取っ手を返すと、その取っ手のコルーチンが続きから動きます。関数を呼び出す形ではなく、移る形になるので、`Task`を何段重ねても、最適化した実行ファイルではスタックが深くなりません。

### 段階3：いくつかを同時に進める

`co_await`を並べて書くと、1つずつ順番に進みます。同時に進めるには、`TaskGroup`を使います。

`code/ch39/include/hako/task.hpp`（抜粋）：

```cpp
    static Detached run(Task<> task, TaskGroup& group) {
        co_await std::move(task);
        if (--group.running_ == 0 && group.waiter_) {
            std::exchange(group.waiter_, nullptr).resume();
        }
    }
```

`start`は、渡された`Task`を最初の待ち合わせまで進めます。最後の1つが終わると、`join`で待っているコルーチンを動かします。ゲームループからは、`running`で残りの数を見ます。

### 段階4：ファイル全体を読む

`code/ch39/src/async_read.cpp`（抜粋）：

```cpp
Task<Result<Buffer>> async_load(Vfs& vfs, Streamer& streamer, BufferPool& pool, VPath path,
                                Priority priority) {
    const auto info = vfs.stat(path);
    HAKO_CO_TRY(info);
    auto buffer = pool.acquire(static_cast<std::size_t>(info->size));
    HAKO_CO_TRY(buffer);
    const auto file = vfs.open(path);
    HAKO_CO_TRY(file);
    const ReadRequest request{.file = *file, .dst = buffer->bytes(), .priority = priority};
    const auto count = co_await async_read(streamer, request);
    HAKO_CO_TRY(vfs.close(*file));
    HAKO_CO_TRY(count);
    if (*count != info->size) {
        co_return fail(Error::end_of_file); // statの後で、ファイルが短くなった
    }
    co_return std::move(*buffer);
}
```

第33章の`load_file`と見比べてください。違うのは、`read`の所が`co_await`になり、`HAKO_TRY`が`HAKO_CO_TRY`になったことだけです。コルーチンの中では`return`の代わりに`co_return`を使うので、マクロも別に用意しました。

引数の`path`は、参照ではなく値で受け取ります。**コルーチンの引数に参照を使うと、止まっている間に、参照先が消えることがあります。** `vfs`や`pool`のように、必ず長く生きるものだけを参照で渡します。

## テスト

この章の最初に挙げた、一覧を読んでから全部を読む処理です。

`code/ch39/tests/task_test.cpp`（抜粋）：

```cpp
// 一覧を読み、そこに書かれたファイルを同時に読んで、つなげる
Task<Result<std::string>> load_level(World& world, std::string name) {
    const auto list = co_await hako::async_load(world.vfs, world.streamer, world.pool,
                                                hako::VPath::parse(name).value());
    HAKO_CO_TRY(list);
    std::vector<std::string> names{""};
    for (const char c : text_of(*list)) {
        if (c == '\n') {
            names.emplace_back();
        } else {
            names.back() += c;
        }
    }
    std::vector<std::string> parts(names.size());
    hako::TaskGroup group;
    for (std::size_t i = 0; i < names.size(); ++i) {
        group.start(load_into(world, names[i], parts[i]));
    }
    co_await group.join();
    std::string all;
    for (const std::string& part : parts) {
        all += part;
    }
    co_return all;
}
```

テストでは、一覧だけを通したところで止め、`load_level`が途中で待っていることを確かめます。

`code/ch39/tests/task_test.cpp`（抜粋）：

```cpp
HAKO_TEST("task: load a list, then everything in it at once") {
    const auto gate = std::make_shared<GateFs>();
    World world(gate);
    world.write("level", "a\nb\nc");
    world.write("a", "forest ");
    world.write("b", "river ");
    world.write("c", "castle");
    Result<std::string> level = hako::fail(Error::io);
    hako::TaskGroup group;
    group.start(store(load_level(world, "level"), level));
    gate->let_through(1); // 一覧だけを通す
    while (world.streamer.poll() == 0) {
        std::this_thread::yield();
    }
    gate->wait_entered(2); // 一覧の後で、次の読み込みが始まっている
    CHECK_EQ(group.running(), 1u);
    gate->let_through(3);
    world.finish(group);
    CHECK_EQ(level.value(), "forest river castle");
    CHECK_EQ(world.pool.lent(), 0u);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe task:
```

```text
[ ok ] task: a loop of asynchronous reads
[ ok ] task: load a list, then everything in it at once
[ ok ] task: errors reach the caller
3 run, 0 failed
```

## 設計を振り返る

**待っている途中のコルーチンは、捨てられません。** 捨てると、読み込み先のメモリも`ReadAwaiter`も消えます。I/Oスレッドは、それを知らずに書き込みます。途中でやめたいときは、要求を取り消し、完了が届くまで待ってから片づけます。`TaskGroup`は、残っているのに破棄されると、`assert`で止まります。

**フレームの確保には、費用がかかります。** コルーチンを1つ始めるたびに、ヒープから確保します。ファイルを読む処理に比べれば小さな時間ですが、1回の更新で何千回も始めるものではありません。`promise_type`に`operator new`を定義すれば、自前のメモリから確保できます。

**例外は使いません。** コルーチンの中で例外が投げられたら、`std::terminate`で終わらせます。失敗は、すべて`Result`で返すという、本書の方針どおりです。

**どちらを使うか。** 1回読んで終わりなら、完了の関数で足ります。順番や待ち合わせがあるなら、コルーチンのほうが読みやすくなります。`Streamer`は、どちらからも使えます。

第6部は、これで終わりです。アーカイブを、画面を止めずに、急ぐ順に、いくつものスレッドで読めるようになりました。第7部では向きを変え、セーブデータを書き込みます。

## 演習

1. **確認**：`load_level`の中で、`TaskGroup`を使わず、`for`の中で`co_await load_into(...)`を順に呼ぶと、結果と時間はどう変わりますか。
2. **改造**：要求の番号を外から受け取れるようにし、待っている`async_read`を取り消せるようにしてください。
3. **設計**：`load_level`の途中で、遊ぶ人が別の地図へ移りました。読み込みを安全にやめるには、どうしますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：Coroutines](https://en.cppreference.com/w/cpp/language/coroutines)
- [Lewis Baker：C++ Coroutines: Understanding Symmetric Transfer](https://lewissbaker.github.io/2020/05/11/understanding_symmetric_transfer)
