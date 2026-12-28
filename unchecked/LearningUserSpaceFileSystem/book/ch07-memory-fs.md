# 第7章　MemoryFs

## この章で作るもの

前章の`Vfs`は、10バイトのファイル1個しか持たないテスト用の実装で動いていました。約束はできましたが、中身がありません。

この章では、すべてをメモリに置く`MemoryFs`を作ります。ファイルの追加、置き換え、削除、一覧ができる、最初の本物のファイルシステムです。

「電源を切れば消えるファイルシステムに使い道があるのか」と思うかもしれません。用途は2つあります。テストと、一時的なデータです。

## 問題：本物のファイルを使うテストは遅い

これからの章では、「この名前のファイルがあるとき」「このファイルを消したとき」というテストを何百個も書きます。そのたびにディスクに小さなファイルを作ると、どれくらいかかるでしょうか。

100バイトのファイルを書いて、読んで、消す。この3つを1組として測りました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe memory-fs
```

| 方法 | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| ホストのファイル | 871 µs | 8.2 µs |
| `MemoryFs`（この章で作るもの） | 0.18 µs | 0.09 µs |

環境は第3章と同じです。500組をまとめて測って割った値の、15回の中央値です。

Windowsでは、1組に約0.9ミリ秒かかりました。1,000組で約0.9秒です。Linuxとの差が大きいのは、ファイルを新しく作って消す操作の重さが、OS、ファイルシステム、ウイルス対策ソフトの検査によって変わるためだと考えられます。ただし、どれがどれだけ効いているかは、この測定では分かりません。

遅さのほかにも問題があります。テストが途中で落ちるとファイルが残り、次のテストの結果を変えてしまいます。2つのテストを同時に走らせると、同じ名前のファイルを奪い合います。メモリ上にあれば、どちらも起こりません。

## 考え方

### ディレクトリは持たない

普通のファイルシステムでは、ファイルを置く前にディレクトリを作ります。`MemoryFs`では省きます。ファイルのパスが分かれば、どんなディレクトリがあるかは決まるからです。

`ui/icon/a.png`というファイルがあるなら、`ui`と`ui/icon`はあります。最後のファイルが消えれば、ディレクトリも消えます。空のディレクトリは作れませんが、ゲームのアセットでは困りません。

その代わり、守るべき規則が1つ増えます。**同じ名前が、ファイルとディレクトリの両方になってはいけません。** `ui`というファイルがあるときに`ui/title.png`を書こうとしたら、断ります。

### パスの順に並べておくと、一覧が作れる

ファイルを、パスの文字コードの順に並べて持つとします。

```text
readme.txt
ui/icon-old.png
ui/icon/a.png
ui/icon/b.png
ui/title.png
```

`ui/`で始まるものは、必ず連続して並びます。最初の`ui/`を見つけて、そうでなくなるまで順に見れば、`ui`の中身が全部分かります。

欲しいのは直下の項目だけなので、`ui/icon/a.png`と`ui/icon/b.png`は、`icon`というディレクトリ1個にまとめます。`icon`の中に1万個のファイルがあっても、1つずつ見る必要はありません。文字コードの表で`/`の次は`0`なので、**`ui/icon0`以上の最初の項目**へ飛べば、`ui/icon/`で始まるものを全部飛び越せます。

### 開いている間に書き換えられたら

ファイルを開いて読んでいる途中に、同じ名前で別の内容が書かれたら、続きは何が読めるべきでしょうか。

| 方針 | 起こること |
|---|---|
| 新しい内容が見える | 前半は古く、後半は新しい、混ざったデータを読む |
| 書き込みを断る | 誰かが閉じ忘れると、いつまでも書けない |
| 開いたときの内容が見え続ける | 古いデータだが、混ざらない |

本書は3番目を選びます。どちらの版でもない混ざったデータは、最も原因を調べにくい不具合になるからです。

実現は簡単です。内容を`std::shared_ptr`で持ち、開いたファイルも同じものを指します。置き換えるときは、中身を書き換えるのではなく、新しい内容を指すようにします。

```mermaid
flowchart LR
    subgraph before["開いた直後"]
        N1["名前 a"] --> C1["old"]
        H1["開いたファイル"] --> C1
    end
    subgraph after["aを置き換えた後"]
        N2["名前 a"] --> C2["new!"]
        H2["開いたファイル"] --> C3["old"]
    end
    before --> after
```

最後の1人が閉じたときに、古い内容は自動的に消えます。その間は新旧の両方がメモリにあることが、この方針の費用です。

## 実装

`code/ch07`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/function_ref.hpp` | 関数を受け取る軽い型 |
| `include/hako/file_system.hpp`、`vfs.hpp`、`src/vfs.cpp` | 一覧の機能`list`を追加 |
| `include/hako/list_children.hpp` | 並んだパスから直下の項目を取り出す |
| `include/hako/memory_fs.hpp`、`src/memory_fs.cpp` | `MemoryFs` |
| `include/hako/error.hpp`、`src/error.cpp` | `already_exists`を追加 |
| `tests/memory_fs_test.cpp`、`bench/memory_fs.*` | テストと測定 |

### 段階1：一覧の約束

`FileSystem`に、一覧を渡す関数を加えます。

`code/ch07/include/hako/file_system.hpp`：

```cpp
#pragma once
// 読み取り用のファイルシステムが満たす約束。
#include "hako/bytes.hpp"
#include "hako/error.hpp"
#include "hako/function_ref.hpp"
#include "hako/handle.hpp"
#include "hako/vpath.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace hako {

struct FileInfo {
    std::uint64_t size = 0;
};

// ディレクトリの中の1項目。nameは、受け取った関数の中だけで有効
struct DirItem {
    std::string_view name;
    bool is_directory = false;
    std::uint64_t size = 0; // ディレクトリなら0
};

using DirVisitor = FunctionRef<void(const DirItem&)>;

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

    // dirの直下を1項目ずつvisitに渡す。順序は決めない。
    // visitの中で、このファイルシステムを変更してはいけない
    virtual Status list(const VPath& dir, DirVisitor visit) const = 0;
};

} // namespace hako
```

項目の配列を返すのではなく、**1項目ごとに、渡された関数を呼びます。** 配列を返すと、名前の文字列を全部コピーして確保しなければなりません。この形なら、`name`は内部の文字列を直接指せます。だからこそ、関数を抜けた後に`name`を使ってはいけません。

渡された関数を受け取る型として、`std::function`は使いません。中に持つものが大きいと、メモリを確保するからです。ここで必要なのは「呼び終わるまでの間だけ、相手の関数を指す」ことです。それだけをする型を作ります。

`code/ch07/include/hako/function_ref.hpp`：

```cpp
#pragma once
// 呼び出せるものへの参照。コピーも確保もしない。引数として受け取るときだけ使う。
#include <memory>
#include <type_traits>
#include <utility>

namespace hako {

template <class Signature>
class FunctionRef;

template <class R, class... Args>
class FunctionRef<R(Args...)> {
public:
    template <class F>
        requires(std::is_object_v<std::remove_reference_t<F>> &&
                 !std::is_same_v<std::remove_cvref_t<F>, FunctionRef> &&
                 std::is_invocable_r_v<R, F&, Args...>)
    FunctionRef(F&& function)
        : object_(const_cast<void*>(static_cast<const void*>(std::addressof(function)))),
          call_([](void* object, Args... args) -> R {
              return (*static_cast<std::remove_reference_t<F>*>(object))(
                  std::forward<Args>(args)...);
          }) {}

    R operator()(Args... args) const { return call_(object_, std::forward<Args>(args)...); }

private:
    void* object_;
    R (*call_)(void*, Args...);
};

} // namespace hako
```

相手の番地と、「その番地を元の型に戻して呼ぶ関数」の2つを持つだけです。同じ役割の`std::function_ref`がC++26にありますが、本書の対象であるC++23にはありません。

この型は、受け取った相手を長持ちさせません。関数の引数として使うのは安全ですが、メンバー変数に保存すると、相手が消えた後に呼んでしまいます。

### 段階2：直下の項目を取り出す

`code/ch07/include/hako/list_children.hpp`：

```cpp
#pragma once
// パスの順に並んだファイル一覧から、あるディレクトリの直下だけを取り出す。
#include "hako/file_system.hpp"

#include <string>

namespace hako {

// filesは、正規化済みのパスをキーにしたstd::map。size_ofは値からファイルのサイズを求める
template <class Map, class SizeOf>
Status list_children(const Map& files, const VPath& dir, SizeOf size_of, DirVisitor visit) {
    std::string prefix(dir.view());
    if (!prefix.empty()) {
        prefix += '/';
    }
    auto it = files.lower_bound(prefix);
    if (!prefix.empty() && (it == files.end() || !it->first.starts_with(prefix))) {
        return fail(Error::not_found);
    }
    while (it != files.end() && it->first.starts_with(prefix)) {
        const std::string_view rest = std::string_view(it->first).substr(prefix.size());
        const std::size_t slash = rest.find('/');
        if (slash == rest.npos) {
            visit({rest, false, size_of(it->second)});
            ++it;
            continue;
        }
        const std::string_view name = rest.substr(0, slash);
        visit({name, true, 0});
        // 文字コードで / の次は 0 なので、このディレクトリの中身を一度に飛び越せる
        it = files.lower_bound(prefix + std::string(name) + '0');
    }
    return {};
}

} // namespace hako
```

`MemoryFs`のメンバーにせず独立した関数にしたのは、次章の`HostDirFs`でも同じ処理が必要になるからです。

### 段階3：MemoryFs

`code/ch07/include/hako/memory_fs.hpp`：

```cpp
#pragma once
// 全部をメモリに置くファイルシステム。テストと一時データに使う。
#include "hako/file_system.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hako {

// [単一] 同時に1つのスレッドからだけ使える
class MemoryFs : public FileSystem {
public:
    // 全体を置き換える。contentはコピーする。
    // すでに開いているファイルからは、置き換える前の内容が見え続ける
    Status write_file(const VPath& path, ByteSpan content);
    Status remove(const VPath& path);

    Result<FileInfo> stat(PathId path) const override;
    Result<Node> open(PathId path) override;
    Result<std::size_t> read(Node node, std::uint64_t offset, MutableByteSpan dst) override;
    void close(Node node) override;
    Status list(const VPath& dir, DirVisitor visit) const override;

private:
    using Content = std::shared_ptr<const std::vector<std::byte>>;
    using Files = std::map<std::string, Content, std::less<>>;

    bool can_create(std::string_view path) const;

    Files files_; // ディレクトリは持たない。ファイルのパスから決まる
    std::map<PathId, Files::iterator> ids_;
    HandleTable<Content, NodeTag> open_;
};

} // namespace hako
```

表が2つあります。`files_`はパスの順に並んだ表で、一覧に使います。`ids_`は`PathId`から`files_`の項目を引く表で、ファイルを開くときに使います。`std::map`の項目を指すイテレーターは、ほかの項目を足しても消しても無効になりません。そのため、`ids_`に持っておけます。

`code/ch07/src/memory_fs.cpp`：

```cpp
#include "hako/memory_fs.hpp"

#include "hako/list_children.hpp"

#include <algorithm>
#include <cstring>

namespace hako {

// 同じ名前のディレクトリがなく、途中の名前がファイルになっていないか
bool MemoryFs::can_create(std::string_view path) const {
    const std::string as_directory = std::string(path) + '/';
    const auto inside = files_.lower_bound(as_directory);
    if (inside != files_.end() && inside->first.starts_with(as_directory)) {
        return false;
    }
    for (std::size_t slash = path.find('/'); slash != path.npos;
         slash = path.find('/', slash + 1)) {
        if (files_.contains(path.substr(0, slash))) {
            return false;
        }
    }
    return true;
}

Status MemoryFs::write_file(const VPath& path, ByteSpan content) {
    if (path.view().empty()) {
        return fail(Error::invalid_argument); // 根はディレクトリ
    }
    auto copy = std::make_shared<const std::vector<std::byte>>(content.begin(), content.end());
    if (const auto same = files_.find(path.view()); same != files_.end()) {
        same->second = std::move(copy);
        return {};
    }
    if (ids_.contains(path.id()) || !can_create(path.view())) {
        return fail(Error::already_exists);
    }
    const auto added = files_.emplace(path.view(), std::move(copy)).first;
    ids_.emplace(path.id(), added);
    return {};
}

Status MemoryFs::remove(const VPath& path) {
    const auto it = files_.find(path.view());
    if (it == files_.end()) {
        return fail(Error::not_found);
    }
    ids_.erase(path.id());
    files_.erase(it);
    return {};
}

Result<FileInfo> MemoryFs::stat(PathId path) const {
    const auto it = ids_.find(path);
    if (it == ids_.end()) {
        return fail(Error::not_found);
    }
    return FileInfo{it->second->second->size()};
}

Result<Node> MemoryFs::open(PathId path) {
    const auto it = ids_.find(path);
    if (it == ids_.end()) {
        return fail(Error::not_found);
    }
    return open_.insert(it->second->second);
}

Result<std::size_t> MemoryFs::read(Node node, std::uint64_t offset, MutableByteSpan dst) {
    const Content* content = open_.get(node);
    if (!content) {
        return fail(Error::stale_handle);
    }
    const std::vector<std::byte>& bytes = **content;
    if (offset >= bytes.size() || dst.empty()) {
        return std::size_t{0};
    }
    const auto begin = static_cast<std::size_t>(offset);
    const std::size_t count = std::min(dst.size(), bytes.size() - begin);
    std::memcpy(dst.data(), bytes.data() + begin, count);
    return count;
}

void MemoryFs::close(Node node) {
    open_.erase(node);
}

Status MemoryFs::list(const VPath& dir, DirVisitor visit) const {
    return list_children(
        files_, dir, [](const Content& content) { return std::uint64_t{content->size()}; }, visit);
}

} // namespace hako
```

`write_file`で断る場合を確認してください。根に書こうとしたとき、ファイルとディレクトリの名前がぶつかるとき、そして`PathId`が偶然一致したときです。最後の1つは、第5章で計算したとおり、まず起こりません。それでも、`MemoryFs`は実行時に名前が決まるので、作成ツールによる事前の検査が受けられません。文字列を持っている以上、確かめる費用は小さいので、ここで断ります。

メモリの確保は、`write_file`と`open`の中で起こります。`read`は、呼び出し側のバッファに写すだけです。

## テスト

開いたファイルの内容が変わらないことを確かめます。

`code/ch07/tests/memory_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("memory: an open file keeps its old content") {
    hako::MemoryFs fs;
    CHECK(fs.write_file(path("a"), bytes("old")).has_value());
    const auto before = fs.open("a"_vp).value();
    CHECK(fs.write_file(path("a"), bytes("new!")).has_value());
    const auto after = fs.open("a"_vp).value();
    CHECK(fs.remove(path("a")).has_value());

    CHECK_EQ(read_all(fs, before), std::string("old"));
    CHECK_EQ(read_all(fs, after), std::string("new!"));
    CHECK(fs.open("a"_vp).error() == Error::not_found);
    CHECK(fs.remove(path("a")).error() == Error::not_found);
    fs.close(before);
    CHECK(fs.read(before, 0, {}).error() == Error::stale_handle);
}
```

一覧のテストでは、紛らわしい名前を選びます。`icon-old.png`は、文字コードの順では`icon/a.png`より前に来ます。`u`は`ui`の途中までの名前で、存在しないディレクトリです。

`code/ch07/tests/memory_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("memory: lists only the direct children") {
    hako::MemoryFs fs;
    CHECK_EQ(list(fs, ""), std::string());
    for (const std::string_view name :
         {"readme.txt", "ui/title.png", "ui/icon/a.png", "ui/icon/b.png", "ui/icon-old.png"}) {
        CHECK(fs.write_file(path(name), bytes("123")).has_value());
    }
    CHECK_EQ(list(fs, ""), std::string("readme.txt=3 ui/"));
    CHECK_EQ(list(fs, "ui"), std::string("icon-old.png=3 icon/ title.png=3"));
    CHECK_EQ(list(fs, "ui/icon"), std::string("a.png=3 b.png=3"));
    CHECK_EQ(list(fs, "u"), std::string("not found"));
    CHECK_EQ(list(fs, "readme.txt"), std::string("not found")); // ファイルは列挙できない
}
```

`code/ch07`で、第2章と同じ3つのコマンドを実行してから、追加したテストだけを動かします。

```powershell
.\out\msvc\tests\Release\hako-tests.exe memory
```

```text
[ ok ] memory: a written file can be read through the vfs
[ ok ] memory: an open file keeps its old content
[ ok ] memory: empty files exist
[ ok ] memory: a name is either a file or a directory
[ ok ] memory: lists only the direct children
5 run, 0 failed
```

## 設計を振り返る

**検索は、表を木としてたどる`std::map`です。** ファイルが1万個なら、比較は13回から14回になります。テストと一時データには十分です。大量のファイルを速く引く方法は、アーカイブを題材に第18章で扱います。

**`write_file`は全体の置き換えだけです。** 途中だけの書き換えや追記はできません。一時データは丸ごと作り直せることが多く、これで足りるからです。少しずつ伸びるログのようなデータには向きません。部分的に書ける本格的なファイルシステムは、第7部で作ります。

**読み込みは必ずコピーします。** メモリ上のデータなら、番地を渡すだけにすればコピーは要りません。しかし、そうすると`FileSystem`の約束が「メモリにあるもの」向けに変わり、ディスク上の実装が同じ形で書けなくなります。

## 演習

1. **確認**：`MemoryFs`に`a/x`、`a.txt`、`a0`の3個だけがあるとき、`files_`の中の並び順と、根の一覧で`visit`に渡される順序を書いてください。
2. **改造**：ファイルの名前を変える関数`rename(from, to)`を、`MemoryFs`の外の関数として作ってください。内容の読み書きには、公開されている関数だけを使います。途中で失敗したとき、元のファイルはどうなりますか。
3. **設計**：`MemoryFs`が使うメモリの合計に上限を付けることになりました。上限を超えたときの動作と、開いたままの古い内容を合計に含めるかどうかを決めてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::map](https://en.cppreference.com/w/cpp/container/map)（ほかの項目を追加、削除しても、イテレーターは無効にならない）
- [cppreference：std::function_ref](https://en.cppreference.com/w/cpp/utility/functional/function_ref)
