# 第54章　総合演習

## この章で作るもの

本書で作った部品を全部つなぎ、1つのプログラムにします。部屋を順に歩くだけの、コンソールで動く小さなゲーム`hako-game`です。

- 部屋のデータを、歩いている間に流し込む
- 部屋を移るたびに、別のスレッドでセーブする
- 遊んでいる間に、新しい版を組み立てる
- 途中で電源が落ちても、続きから始められる
- 起動し直すと、新しい版になる

## 問題：つなぐ順番と、片づける順番

部品はどれも動いています。それでも、つないだときに初めて問題になることがあります。

- セーブのスレッドと、読み込みのスレッドが、同じ部品に触っていないか
- 新しい版を組み立てている間に、古い版を読み続けられるか
- 終わるとき、まだ動いている仕事は、どの順で片づけるのか

## 考え方

### だれが、どのスレッドで使うか

```mermaid
flowchart TD
    main["メインスレッド<br/>poll、部屋の移動"] --> streamer["Streamer"]
    streamer --> archive["今の版の<br/>アーカイブ"]
    saver["セーブのスレッド"] --> slot["SaveSlot → SaveFs"]
    updater["更新のスレッド"] --> install["Installation"]
    install --> next["次の版の<br/>アーカイブ"]
    archive -.->|"読むだけ"| install
```

`SaveFs`への書き込みは、セーブのスレッドだけが行います。`Installation`に触るのは、更新が始まった後は、更新のスレッドだけです。今の版のアーカイブは、両方から読まれますが、だれも書き換えません。

部品の側で全部にロックを付ける代わりに、使う側で担当を決めました。第34章で、クラスごとに「[単一]」「[任意]」と書いておいたのが、ここで役に立ちます。

### 片づける順番

作った順と逆に片づけます。C++の変数は、宣言と逆の順に破棄されるので、宣言の順がそのまま設計になります。

1. 部屋の読み込みが、全部終わるのを待つ。コルーチンが、`Streamer`からの完了を待っているため
2. `Streamer`を破棄する
3. 部屋のメモリを返す
4. 更新のスレッドと、セーブのスレッドが終わるのを待つ
5. ファイルシステムを閉じる

## 実装

`code/ch54`は、前章の完成状態に`demo/`を加えたものです。ライブラリは変わりません。

| ファイル | 内容 |
|---|---|
| `demo/world.cpp` | 12部屋のデータと、第1版、第2版への差分を作る |
| `demo/game.cpp` | ゲーム本体 |
| `demo/game_test.cmake` | 通しで動かすテスト |

### 段階1：起動する

`code/ch54/demo/game.cpp`（抜粋）：

```cpp
    // 起動：インストールされている版と、セーブデータを開く
    auto game = hako::Installation::open(dir / "game", hako::open_native_file);
    HAKO_TRY(game);
    auto archive = game->mount();
    HAKO_TRY(archive);
    auto save_file = hako::open_native_file(dir / "save.img", OpenMode::read_write);
    HAKO_TRY(save_file);
    auto saves = hako::SaveFs::mount(std::move(*save_file));
    HAKO_TRY(saves);
    auto loaded = load_state(*saves);
    HAKO_TRY(loaded);
    GameState state = *loaded;
```

どこかで失敗したら、理由を返して終わります。`load_state`は、第49章の`SaveSlot`を使い、壊れていない、いちばん新しい世代を読みます。

### 段階2：部屋を流し込む

1つの部屋は、名前、形、模様の3つのファイルです。同時に頼み、全部がそろうのを待ちます。

`code/ch54/demo/game.cpp`（抜粋）：

```cpp
hako::Task<> load_room(Assets assets, std::uint32_t number, Room& room) {
    const std::string at = std::format("rooms/{:02}/", number % room_count);
    std::optional<hako::Buffer> title;
    hako::TaskGroup parts;
    parts.start(load_part(assets, path(at + "title.txt"), title, room.status));
    parts.start(load_part(assets, path(at + "mesh.dat"), room.mesh, room.status));
    parts.start(load_part(assets, path(at + "texture.dat"), room.texture, room.status));
    co_await parts.join();
    if (title) {
        room.title = text_of(*title);
    }
    room.ready = true;
}
```

今の部屋に入ったら、すぐに次の部屋を読み始めます。メモリに置くのは、いつも2部屋だけです。

`code/ch54/demo/game.cpp`（抜粋）：

```cpp
            const auto start = Clock::now();
            streamer.poll(std::chrono::milliseconds(2));
            Room& room = rooms[0];
            status = room.status;
            if (!room.ready) {
                ++late_frames; // まだ読み終わっていないので、入り口で待つ
            } else if (!entered) {
                entered = true;
                state.gold += 10;
                std::printf("  %s (%zu + %zu bytes)\n", room.title.c_str(),
                            room.mesh->bytes().size(), room.texture->bytes().size());
                loading.start(load_room(assets, state.room + 1, rooms[1])); // 次の部屋を先に読む
            } else if (++step == options.frames_per_room && rooms[1].ready) {
                ++state.room;
                step = 0;
                entered = false;
                rooms[0] = std::exchange(rooms[1], Room());
                saver.request(state);
                if (options.cut_power && state.room == last) {
                    std::puts("the power went out!");
                    std::fflush(stdout);
                    std::_Exit(3); // 後片づけをせずに終わる。セーブも、途中で止まる
                }
            } else if (step >= options.frames_per_room) {
                --step;
                ++late_frames;
            }
            longest_ms =
                std::max(longest_ms,
                         std::chrono::duration<double, std::milli>(Clock::now() - start).count());
```

`poll`に使う時間は、1フレームに2ミリ秒までにしました（第38章）。間に合わなければ、入り口で待ち、`late_frames`に数えます。

### 段階3：別のスレッドでセーブする

`code/ch54/demo/game.cpp`（抜粋）：

```cpp
// 別のスレッドでセーブする。間に合わなければ、途中の状態は飛ばし、最新の状態だけを残す
class Saver {
public:
    explicit Saver(hako::SaveFs& saves) : saves_(saves), thread_([this] { run(); }) {}
    ~Saver() { static_cast<void>(finish()); }

    void request(const GameState& state) {
        const std::scoped_lock lock(mutex_);
        next_ = state;
        changed_.notify_one();
    }

    // 頼んだセーブが終わるまで待つ。1度でも失敗していれば、その理由を返す
    Status finish() {
        {
            const std::scoped_lock lock(mutex_);
            stop_ = true;
            changed_.notify_one();
        }
        if (thread_.joinable()) {
            thread_.join();
        }
        return status_;
    }

private:
    void run() {
        std::unique_lock lock(mutex_);
        for (;;) {
            changed_.wait(lock, [this] { return next_ || stop_; });
            if (!next_) {
                return;
            }
            const GameState state = *std::exchange(next_, std::nullopt);
            lock.unlock();
            const Status status = save_state(saves_, state);
            lock.lock();
            if (!status) {
                status_ = status;
            }
        }
    }

    hako::SaveFs& saves_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<GameState> next_;
    bool stop_ = false;
    Status status_;
    std::thread thread_; // 最後に作り、ほかの準備ができてから動かす
};
```

渡すのは、`GameState`の**コピー**です。セーブしている間に、ゲームが先へ進んでも、書く内容は変わりません。前のセーブが終わる前に次を頼まれたら、最新の1つだけを残します。

### 段階4：遊んでいる間に更新する

`code/ch54/demo/game.cpp`（抜粋）：

```cpp
// 今の版に当てられるパッチなら、新しい版を組み立てて、次の起動から使うようにする
Status update(hako::Installation& game, const fs::path& patch_file) {
    const auto patch = hako::open_native_file(patch_file, OpenMode::read_only);
    HAKO_TRY(patch);
    const auto header = hako::read_header<hako::BinaryPatchHeader>(
        **patch, 0, hako::binary_patch_magic, hako::binary_patch_version);
    HAKO_TRY(header);
    if (header->from_id != game.current()) {
        return {}; // もう当ててある
    }
    auto opened = hako::open_native_file(game.path_of(game.current()), OpenMode::read_only);
    HAKO_TRY(opened);
    const std::shared_ptr<hako::BlockDevice> from = std::move(*opened);
    return game.update(header->to_id, header->file_size, [&](hako::BlockDevice& out) {
        return hako::apply_binary_patch(from, **patch, out);
    });
}
```

新しい版は、別のファイルに組み立てられます。遊んでいる側は、開いたままの古いアーカイブを読み続けます（第30章）。

## 動かす

ビルドしてから、データを用意します。

```powershell
.\out\msvc\demo\Release\hako-game.exe setup out\play
```

初めて遊びます。

```powershell
.\out\msvc\demo\Release\hako-game.exe play out\play --rooms 3
```

```text
version 1, continue from room 0 with 0 gold
  Room 0 (400000 + 1000000 bytes)
  Room 1 (400000 + 1000000 bytes)
  Room 2 (400000 + 1000000 bytes)
saved at room 3 with 30 gold
```

次は、最後のセーブを頼んだ直後に、いきなり終わらせます。

```powershell
.\out\msvc\demo\Release\hako-game.exe play out\play --rooms 2 --cut-power
```

```text
version 1, continue from room 3 with 30 gold
  Room 3 (400000 + 1000000 bytes)
  Room 4 (400000 + 1000000 bytes)
the power went out!
```

続きから始めます。今度は、遊んでいる間に更新もします。

```powershell
.\out\msvc\demo\Release\hako-game.exe play out\play --rooms 2 --update
```

```text
version 1, continue from room 4 with 40 gold
  Room 4 (400000 + 1000000 bytes)
  Room 5 (400000 + 1000000 bytes)
saved at room 6 with 60 gold
a new version is ready: restart to use it
```

更新は終わりましたが、`Room 4`も`Room 5`も、前の版のままです。このプログラムは、起動したときに開いたアーカイブを、最後まで使います。

出力の最後には、間に合わなかったフレームの数と、いちばん長いフレームの時間も表示されます（標準エラー出力なので、上には載せていません）。この環境では、どの回も、間に合わなかったのは1回だけでした。起動した直後の、最初の部屋を待つフレームです。

もう一度起動すると、新しい版になっています。

```powershell
.\out\msvc\demo\Release\hako-game.exe play out\play --rooms 2
```

```text
version 2, continue from room 6 with 60 gold
  Room 6, now with a fountain (420000 + 1000000 bytes)
  Room 7 (400000 + 1000000 bytes)
saved at room 8 with 80 gold
```

`Room 6`に噴水ができ、形のデータが大きくなりました。セーブデータは、版が変わっても続いています。

`--cut-power`は、プログラムを突然終わらせるだけです。本物の停電と違い、OSに渡し終えた内容は残ります。停電の再現は、第45章からの`FaultInjectionDevice`が受け持っています。

## テスト

上の流れを、短いフレーム時間で通して動かします。

`code/ch54/demo/game_test.cmake`（抜粋）：

```cmake
run_game(0 "" setup "${DIR}")
run_game(0 "version 1, continue from room 0.*saved at room 2 with 20 gold" play "${DIR}" --rooms 2 --fast)
run_game(3 "continue from room 2 with 20 gold.*power went out" play "${DIR}" --rooms 2 --cut-power --fast)
# 最後のセーブは、間に合ったかもしれないし、間に合わなかったかもしれない
run_game(0 "version 1, continue from room (2 with 20|3 with 30|4 with 40) gold.*restart" play "${DIR}" --rooms 2 --update --fast)
run_game(0 "version 2, continue from room (4 with 40|5 with 50|6 with 60) gold.*fountain" play "${DIR}" --rooms 2 --fast)
```

```powershell
ctest --preset msvc-release -R demo_game
```

`--cut-power`の後は、最後のセーブが間に合ったかどうかで、続きの場所が変わります。どちらも正しいので、テストは両方を認めています。どの場合も、部屋の番号と金貨の数は、必ず対応しています。

## 設計を振り返る

このプログラムで、ファイルを読む部分のコードは、どこにも`std::ifstream`を使っていません。どの部品も、`FileSystem`か`BlockDevice`という、小さな約束だけを通してつながっています。第6章で`FileSystem`の4個の関数を決めたときには、パッチも、停電も、コルーチンもありませんでした。

一方で、置いてきたものもあります。

- **通信**：更新のデータは、手元のファイルから読んだ。本物では、途切れる通信と、偽の配布元への備えが要る
- **画面とメモリの受け渡し**：読んだデータを、GPUに渡すところは作っていない（付録D）
- **悪意のある入力**：壊れたデータと、わざと作られたデータは違う（付録G）
- **家庭用ゲーム機と携帯電話**：それぞれの約束に合わせた、`BlockDevice`が要る

### ここから先へ

自分のゲームに入れるなら、全部を一度に入れる必要はありません。次の順を勧めます。

1. `Vfs`と`HostDirFs`だけを入れ、ファイルを開く場所を1か所に集める
2. 配布のときだけ、`ArchiveFs`に切り替える
3. 読み込みで画面が止まるようになったら、`Streamer`を入れる
4. 更新の量が問題になったら、パッチを入れる
5. セーブは、第50章の表を見て、いちばん簡単な方法から選ぶ

どの段階でも、そこで止めて構いません。

## 演習

1. **確認**：`--update`と`--cut-power`を同時に付けると、更新の途中で終わることがあります。次に`--update`を付けて起動すると、何が起こりますか。
2. **改造**：配布元からの読み込みを、`FlakyDevice`のように、ときどき失敗させてください。遊んでいる人には、何を伝えますか。
3. **設計**：部屋が一直線ではなく、どちらへ行くか分からない地図だったとします。どの部屋を、どの優先度で読みますか。読んだのに使わなかった部屋は、いつ捨てますか。

解答例は[付録E](appendix-e.md)にあります。
