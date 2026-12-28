# 第6章　ファイルの抽象化と世代付きハンドル

## この章で作るもの

前章で、ファイルを指す名前`PathId`ができました。しかし、それを受け取ってファイルを開く相手がまだいません。

この章では、第2部の土台になる3つの部品を作ります。

- `FileSystem`：ファイルの置き場所が満たす約束
- `HandleTable`：開いているファイルを管理する表
- `Vfs`：ゲームコードから見える入口

本物のファイルを扱う`FileSystem`は、次章から作ります。この章では、10バイトのファイルを1個だけ持つテスト用の実装で、仕組みが動くことを確かめます。

## 問題：番号だけでは、別のファイルを読んでしまう

ファイルを開いたら、その後の操作のために「どのファイルか」を指す目印が必要です。すぐに思いつくのは、内部の表の番号を返すことです。閉じたら番号を空け、次に開くファイルで使い回します。

この方法を小さなプログラムにしました。`ui/title.png`を開いて閉じ、その番号を持ったまま、別のファイル`save/slot1.dat`を開きます。

```powershell
.\out\msvc\examples\Release\stale-index.exe
```

```text
number: after close : (closed)
number: after reuse : save/slot1.dat
handle: old = {0, 1}, new = {0, 2}
handle: after reuse : (stale handle)
```

2行目を見てください。タイトル画面の画像を指していたはずの番号が、セーブデータを指しています。閉じた直後なら「閉じている」と気づけますが、番号が使い回された後は気づけません。

ゲームでは、これが起こりやすい条件がそろっています。画面が切り替わったのに、前の画面の部品が番号を持ち続けている。読み込みを取り消したのに、終わった通知が後から届く。どちらの場合も、エラーは出ず、間違ったデータが静かに読まれます。発生するかどうかはファイルを開く順番しだいなので、再現も難しくなります。

出力の後半は、この章で作る仕組みの結果です。古い目印を使ったことが、はっきり分かっています。

## 考え方1：世代で見分ける

**ハンドル（handle）**は、開いたファイルを指す目印です。本書のハンドルは、番号に**世代（generation）**を組み合わせます。世代は、同じ番号の枠が何回目に使われているかを表す数です。

上のプログラムで、枠0に何が起きたかを追ってみます。

| 操作 | 枠0の世代 | 枠0の中身 | 返したハンドル |
|---|---:|---|---|
| 最初 | 0 | 空 | |
| `ui/title.png`を入れる | 1 | `ui/title.png` | {0, 1} |
| 消す | 1 | 空 | |
| `save/slot1.dat`を入れる | 2 | `save/slot1.dat` | {0, 2} |

古いハンドル{0, 1}で引くと、枠0の世代は2なので一致しません。比較1回で、使い回しに気づけます。

世代0は、どのハンドルにも使いません。そのため、初期値のままのハンドル{0, 0}は、いつ使っても無効です。

### 世代はいつ尽きるか

世代は32ビットなので、同じ枠を約43億回使うと一周します。1秒に1,000回、同じ枠で開け閉めを続けると約50日です。普通のゲームでは届きませんが、動き続けるサーバーなら届くかもしれません。

対策は簡単です。**世代を使い切った枠は、二度と使わない**ことにします。失うのは枠1個分のメモリだけです。

## 考え方2：入口と置き場所を分ける

ゲームコードは、ファイルがメモリ上にあるのか、ディスク上にあるのか、アーカイブの中にあるのかを知る必要はありません。そこで、間に`FileSystem`という約束を置きます。

```mermaid
flowchart TB
    G[ゲームコード] -->|FileHandle| V["Vfs<br/>ハンドルの表を持つ"]
    V -->|Node| F["FileSystemの実装<br/>（この章ではテスト用の1種類だけ）"]
```

目印が2種類あることに気づいたでしょうか。`FileHandle`はゲームコードと`Vfs`の間で使います。`Node`は`Vfs`とファイルシステムの間で使い、その意味は実装ごとに違います。例えばアーカイブなら、目次の何番目かという番号だけで十分です。

ハンドルの有効・無効は`Vfs`が1か所で調べます。`FileSystem`の実装は、渡された`Node`が正しいと信じてかまいません。

### 仮想関数の費用

`FileSystem`は仮想関数で切り替えます。呼び出しのたびに関数の番地を調べる分、直接呼ぶより遅くなりますが、差は数ナノ秒です。第3章の測定では、16 KiBを読むだけで、最も速い方式でも約3マイクロ秒かかりました。間接呼び出しの費用は、その中に埋もれます。

テンプレートで切り替えれば、この費用は消えます。その代わり、どのファイルシステムを使うかをコンパイル時に決めなければなりません。DLCがあるかどうかは起動してみないと分からないので、本書には仮想関数が合っています。

## 実装

`code/ch06`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/handle.hpp` | ハンドルと表 |
| `include/hako/file_system.hpp` | ファイルシステムの約束 |
| `include/hako/vfs.hpp`、`src/vfs.cpp` | 入口 |
| `include/hako/error.hpp`、`src/error.cpp` | `stale_handle`を追加 |
| `tests/handle_test.cpp`、`tests/vfs_test.cpp` | テスト |
| `examples/stale_index.cpp` | 冒頭の実験 |

### 段階1：ハンドルの表

`code/ch06/include/hako/handle.hpp`：

```cpp
#pragma once
// 番号と世代の組で、表の中の値を指す。消した後に古い番号を使うと、必ず気づける。
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace hako {

// Tagは種類を区別するためだけの型。ファイルのハンドルを、別の表に渡せないようにする
template <class Tag>
struct Handle {
    std::uint32_t index = 0;
    std::uint32_t generation = 0; // 0は使われない。初期値のままのハンドルは常に無効
    friend bool operator==(Handle, Handle) = default;
};

// [単一] 同時に1つのスレッドからだけ使える
template <class T, class Tag, std::uint32_t MaxGeneration = 0xFFFF'FFFF>
class HandleTable {
public:
    Handle<Tag> insert(T value) {
        if (first_free_ == none) {
            first_free_ = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        }
        const std::uint32_t index = first_free_;
        Slot& slot = slots_[index];
        first_free_ = std::exchange(slot.next_free, none);
        slot.value.emplace(std::move(value));
        return {index, ++slot.generation};
    }

    // 無効なハンドルならnullptr。返すポインターは、次のinsertかeraseまで有効
    T* get(Handle<Tag> handle) {
        if (handle.index >= slots_.size()) {
            return nullptr;
        }
        Slot& slot = slots_[handle.index];
        return slot.generation == handle.generation && slot.value ? &*slot.value : nullptr;
    }

    // 表から外して返す。無効なハンドルならnullopt
    std::optional<T> erase(Handle<Tag> handle) {
        T* value = get(handle);
        if (!value) {
            return std::nullopt;
        }
        std::optional<T> removed(std::move(*value));
        Slot& slot = slots_[handle.index];
        slot.value.reset();
        if (slot.generation != MaxGeneration) { // 世代を使い切った枠は、二度と使わない
            slot.next_free = std::exchange(first_free_, handle.index);
        }
        return removed;
    }

private:
    static constexpr std::uint32_t none = 0xFFFF'FFFF;

    struct Slot {
        std::optional<T> value;
        std::uint32_t generation = 0;
        std::uint32_t next_free = none; // 空いている枠どうしをつなぐ
    };

    std::vector<Slot> slots_;
    std::uint32_t first_free_ = none;
};

} // namespace hako
```

**`Tag`は、種類を区別するためだけの引数です。** 中身を定義する必要もありません。`Handle<struct FileTag>`と`Handle<struct NodeTag>`は別の型になるので、取り違えるとコンパイルエラーになります。

**空いた枠は、鎖のようにつないで管理します。** `first_free_`が最初の空き枠を指し、各枠の`next_free`が次の空き枠を指します。空き枠を探すために表を端から見る必要がなく、追加も削除も、表の大きさによらず同じ手間で終わります。

**`get`が返すポインターを長く持ってはいけません。** `insert`で`std::vector`が伸びると、値が別の場所へ移るからです。だからこそ、表の外にはポインターではなくハンドルを渡します。

**メモリの確保は`insert`の中だけで起こります。** 表が過去の最大の大きさを超えるときに限られ、読み込みのたびに呼ばれる`get`では起こりません。

### 段階2：ファイルシステムの約束

`code/ch06/include/hako/file_system.hpp`：

```cpp
#pragma once
// 読み取り用のファイルシステムが満たす約束。
#include "hako/bytes.hpp"
#include "hako/error.hpp"
#include "hako/handle.hpp"
#include "hako/vpath.hpp"

#include <cstddef>
#include <cstdint>

namespace hako {

struct FileInfo {
    std::uint64_t size = 0;
};

// 開いたファイルを、ファイルシステムの実装の中で指す番号。意味は実装ごとに違う
using Node = Handle<struct NodeTag>;

// [単一] 同時に1つのスレッドからだけ使える
class FileSystem {
public:
    virtual ~FileSystem() = default;

    virtual Result<FileInfo> stat(PathId path) const = 0;
    virtual Result<Node> open(PathId path) = 0;

    // offsetから読み、読めたバイト数を返す。dst.size()より少ないのは末尾に届いたときだけで、
    // offsetが末尾以降なら0。読み込み先は呼び出し側が用意する
    virtual Result<std::size_t> read(Node node, std::uint64_t offset, MutableByteSpan dst) = 0;

    virtual void close(Node node) = 0;
};

} // namespace hako
```

`read`の約束は、第4章の`read_host_file`と違います。あちらは、求めた長さに足りなければ失敗でした。こちらは、読めた分の長さを返します。

ゲームコードは、ファイルの長さを知らないまま、決まった大きさのバッファで順に読むことがあります。その場合、最後の1回は必ず短くなります。それを失敗と呼ぶのは不自然です。短くなる理由は「末尾に届いたとき」だけだと約束しているので、呼び出し側は、途中で切れたデータと正しい終わりを混同せずに済みます。

位置を引数で受け取ることにも理由があります。「今の位置」をファイルに覚えさせると、2か所から同じファイルを読むだけで互いの位置を壊します。毎回渡せば、覚えておく状態が1つ減ります。

コメントの`[単一]`は、同時に1つのスレッドからだけ使えるという意味です。この約束は第34章で見直します。

### 段階3：入口

`code/ch06/include/hako/vfs.hpp`：

```cpp
#pragma once
// ゲームコードから見える、ファイルの入口。
#include "hako/file_system.hpp"

#include <memory>

namespace hako {

using FileHandle = Handle<struct FileTag>;

// [単一] 同時に1つのスレッドからだけ使える
class Vfs {
public:
    explicit Vfs(std::shared_ptr<FileSystem> root) : root_(std::move(root)) {}

    Result<FileInfo> stat(PathId path) const;
    Result<FileHandle> open(PathId path);
    Result<std::size_t> read(FileHandle file, std::uint64_t offset, MutableByteSpan dst);
    Status close(FileHandle file);

private:
    std::shared_ptr<FileSystem> root_;
    HandleTable<Node, FileTag> files_;
};

} // namespace hako
```

`code/ch06/src/vfs.cpp`：

```cpp
#include "hako/vfs.hpp"

namespace hako {

Result<FileInfo> Vfs::stat(PathId path) const {
    return root_->stat(path);
}

Result<FileHandle> Vfs::open(PathId path) {
    return root_->open(path).transform([&](Node node) { return files_.insert(node); });
}

Result<std::size_t> Vfs::read(FileHandle file, std::uint64_t offset, MutableByteSpan dst) {
    const Node* node = files_.get(file);
    if (!node) {
        return fail(Error::stale_handle);
    }
    return root_->read(*node, offset, dst);
}

Status Vfs::close(FileHandle file) {
    const auto node = files_.erase(file);
    if (!node) {
        return fail(Error::stale_handle);
    }
    root_->close(*node);
    return {};
}

} // namespace hako
```

`open`で使っている`transform`は、`std::expected`の機能です。第4章の`and_then`は、次の処理も失敗しうるときに使いました。`transform`は、成功した値を別の値に変えるだけで、その処理が失敗しないときに使います。

`close`は、無効なハンドルを渡されると`stale_handle`を返します。2回閉じる間違いは害がないように見えますが、番号だけの方式なら、他人のファイルを閉じてしまう重大な不具合になります。気づけるなら、知らせるべきです。

`error.hpp`と`error.cpp`には、`stale_handle`の1行ずつを足しました。`error_test.cpp`の一覧にも加えています。

`code/ch06/include/hako/error.hpp`（抜粋）：

```cpp
enum class Error : std::uint8_t {
    not_found,        // その名前のものがない
    io,               // OSが読み書きに失敗した
    end_of_file,      // 求めた長さに届かず終わった
    invalid_argument, // 呼び出し方が誤っている
    stale_handle,     // 閉じた後のハンドルを使った
};
```

## テスト

まず、冒頭の問題が起きないことです。

`code/ch06/tests/handle_test.cpp`（抜粋）：

```cpp
HAKO_TEST("handle: a reused slot does not accept the old handle") {
    Table table;
    const auto a = table.insert("a");
    CHECK_EQ(*table.erase(a), std::string("a"));
    const auto b = table.insert("b");
    CHECK_EQ(a.index, b.index);
    CHECK(a != b);
    CHECK(table.get(a) == nullptr);
    REQUIRE(table.get(b));
    CHECK_EQ(*table.get(b), std::string("b"));
}
```

世代を43億回使い切るテストは、時間がかかりすぎます。`HandleTable`の3番目の引数で上限を2に下げれば、すぐに確かめられます。

`code/ch06/tests/handle_test.cpp`（抜粋）：

```cpp
HAKO_TEST("handle: a slot retires when its generations run out") {
    hako::HandleTable<int, TestTag, 2> table;
    const auto first = table.insert(1);
    table.erase(first);
    const auto second = table.insert(2);
    CHECK_EQ(second.index, 0u);
    table.erase(second);
    CHECK_EQ(table.insert(3).index, 1u);
    CHECK(table.get(first) == nullptr);
}
```

`Vfs`のテストでは、開いた数を数えるファイルシステムを使います。2回閉じても、ファイルシステムには1回しか届かないことを確かめます。

`code/ch06/tests/vfs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("vfs: missing files and stale handles are told apart") {
    const auto fs = std::make_shared<OneFileFs>();
    hako::Vfs vfs(fs);
    CHECK(vfs.open("data/none.bin"_vp).error() == Error::not_found);

    const auto file = vfs.open("data/ten.bin"_vp).value();
    CHECK_EQ(fs->open_count, 1);
    CHECK(vfs.close(file).has_value());
    CHECK_EQ(fs->open_count, 0);
    std::array<std::byte, 4> buffer{};
    CHECK(vfs.read(file, 0, buffer).error() == Error::stale_handle);
    CHECK(vfs.close(file).error() == Error::stale_handle);
    CHECK_EQ(fs->open_count, 0); // 2回目のcloseは、ファイルシステムに届かない
}
```

`code/ch06`で、第2章と同じ3つのコマンドを実行します。追加したテストだけを動かすこともできます。

```powershell
.\out\msvc\tests\Release\hako-tests.exe handle
```

```text
[ ok ] handle: a reused slot does not accept the old handle
[ ok ] handle: invalid handles are rejected
[ ok ] handle: freed slots are reused before the table grows
[ ok ] handle: a slot retires when its generations run out
[ ok ] handle: works with move-only values
[ ok ] vfs: reads through a handle
[ ok ] vfs: missing files and stale handles are told apart
7 run, 0 failed
```

## 設計を振り返る

**ポインターを返す設計もあります。** `std::shared_ptr<File>`を返せば、使っている間は消えないので、古い番号の問題は起こりません。小さなツールなら、そのほうが簡単です。ただし、ゲームコードのどこか1か所が手放し忘れると、ファイルがいつまでも閉じません。ハンドルなら、閉じる時期を`Vfs`の側で決められます。

**ハンドルは自動では閉じません。** デストラクターで閉じる型を上に作ることもできます。演習2で作ります。

**検査の費用は、メモリの参照と比較が数回です。** Releaseビルドで省く選択もありますが、古いハンドルの不具合は開発中に見つからず、発売後に起こりがちです。本書では常に検査します。

残っている制約です。

- 複数のスレッドから使えません（第34章）
- `Vfs`が持てるファイルシステムは1個だけです（第9章）

## 演習

1. **確認**：`HandleTable`に、`a`、`b`、`c`を順に入れ、`b`、`a`の順に消し、`d`、`e`を順に入れました。`d`と`e`のハンドルの番号と世代はそれぞれいくつですか。
2. **改造**：スコープを抜けると自動的に閉じる`ScopedFile`を作ってください。コピーはできず、ムーブはできるようにします。
3. **設計**：ハンドルを64ビットではなく32ビットに収めたいという要望が来ました。番号と世代に何ビットずつ割り当てますか。ファイルのハンドルと、弾丸のように大量に作られて消える物のハンドルで、答えは変わりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::expected::transform](https://en.cppreference.com/w/cpp/utility/expected/transform)
