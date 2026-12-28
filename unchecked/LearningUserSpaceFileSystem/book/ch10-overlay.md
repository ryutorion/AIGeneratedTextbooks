# 第10章　オーバーレイ

## この章で作るもの

前章で、パスの先頭によってファイルシステムを選べるようになりました。ただし、1つの場所に置けるのは1個だけです。

この章では、同じ場所に何枚も重ねられるようにします。上に重ねた層に同じ名前のファイルがあれば、そちらが見えます。パッチ、DLC、mod、開発中の差し替えは、すべてこの仕組みで表せます。

## 問題：1個のファイルを直すために、全体を置き換えるのか

発売したゲームに誤字が見つかりました。直すのは`title.txt`の1個です。ところが、今の`Vfs`で同じ場所に置けるファイルシステムは1個なので、アセット全体を作り直して入れ替えることになります。

`title.txt`だけを別の場所、例えば`patch`の下に置く方法もあります。しかし、それではゲームコードの側が「まず`patch/title.txt`を探し、なければ`title.txt`」と書かなければなりません。すべての読み込みに、この手順が必要です。しかも、**いらなくなったファイルを消す方法がありません。**

## 考え方：上から順に探す

**オーバーレイ（overlay）**は、複数のファイルシステムを同じ場所に重ね、1つに見せる仕組みです。重ねた1枚ずつを**層（layer）**と呼びます。

ファイルを探すときは、上の層から順に尋ね、最初に見つかったものを使います。

| 層 | 優先度 | `title.txt` | `map01.txt` | `help.txt` |
|---|---:|---|---|---|
| 開発中のファイル | 20 | | map (editing) | |
| パッチ | 10 | title v2 | | （削除の印） |
| 本体 | 0 | title v1 | map v1 | help v1 |
| **見えるもの** | | **title v2** | **map (editing)** | **なし** |

### 削除の印

`help.txt`の列を見てください。パッチで消したいのに、本体の層には残っています。本体は読むだけなので、書き換えられません。

パッチの層に`help.txt`を入れなければ、「この層にはない」と判断され、下の本体が見えてしまいます。「ない」と「消した」は、区別しなければなりません。

そこで、「この名前のファイルは消えたことにする」という項目を層に入れます。これを**削除の印（tombstone）**と呼びます。英語は「墓石」という意味です。検索が削除の印に当たったら、下の層を見ずに「見つからない」と答えます。

層に尋ねたときの答えは4種類になります。

| 層の答え | `Vfs`の動作 |
|---|---|
| ある | それを使う |
| ない（`not_found`） | 1つ下の層に進む |
| 削除の印（`deleted`） | 探すのをやめ、`not_found`を返す |
| 読み書きの失敗（`io`など） | 探すのをやめ、その失敗を返す |

4番目も大切です。パッチの読み込みに失敗したとき、下の層に進むと、修正前のファイルが何事もなかったように読まれます。壊れているなら、壊れていると伝えるべきです。

### 重ねる順序

上下の決め方には、マウントした順にする方法と、数値で優先度を決める方法があります。

マウントした順だけに頼ると、起動した後にDLCを追加したとき、必ず一番上に載ります。パッチや開発中のファイルより上に来てしまい、直したはずのファイルが古いものに戻ることがあります。優先度を数値で渡せば、後からでも間に入れられます。本書は数値を使い、同じ数値なら後から置いたほうを上にします。

## 実装

`code/ch10`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 変更 |
|---|---|
| `include/hako/error.hpp`、`src/error.cpp` | `deleted`を追加 |
| `include/hako/file_system.hpp` | `DirItem`に`is_deleted`を追加 |
| `include/hako/list_children.hpp`、`src/host_dir_fs.cpp` | 上の変更に合わせる |
| `include/hako/memory_fs.hpp`、`src/memory_fs.cpp` | `mark_deleted`を追加 |
| `include/hako/vfs.hpp`、`src/vfs.cpp` | 層を重ねる |
| `tests/overlay_test.cpp` | テスト |
| `examples/overlay_demo.cpp` | 上の表の実演 |
| `bench/overlay.*` | 層の数と費用の測定 |

### 段階1：削除の印を表す

エラーに`deleted`を加えます。`FileSystem`と`Vfs`の間だけで使う値で、ゲームコードには渡りません。

`code/ch10/include/hako/error.hpp`（抜粋）：

```cpp
enum class Error : std::uint8_t {
    not_found,        // その名前のものがない
    io,               // OSが読み書きに失敗した
    end_of_file,      // 求めた長さに届かず終わった
    invalid_argument, // 呼び出し方が誤っている
    stale_handle,     // 閉じた後のハンドルを使った
    already_exists,   // 同じ名前のものがあり、同居できない
    deleted,          // この層で削除の印が付いている。Vfsの外には出ない
};
```

`DirItem`には、削除の印かどうかを示す項目を足します。

`code/ch10/include/hako/file_system.hpp`（抜粋）：

```cpp
// ディレクトリの中の1項目。nameは、受け取った関数の中だけで有効
struct DirItem {
    std::string_view name = {};
    bool is_directory = false;
    bool is_deleted = false; // 削除の印。Vfsの一覧には現れない
    std::uint64_t size = 0;  // ディレクトリなら0
};
```

`list_children`は、サイズの代わりに`DirItem`を受け取るようにします。

`code/ch10/include/hako/list_children.hpp`：

```cpp
#pragma once
// パスの順に並んだファイル一覧から、あるディレクトリの直下だけを取り出す。
#include "hako/file_system.hpp"

#include <string>

namespace hako {

// filesは、正規化済みのパスをキーにしたstd::map。describeは値からDirItemを作る（nameは後で入れる）
template <class Map, class Describe>
Status list_children(const Map& files, const VPath& dir, Describe describe, DirVisitor visit) {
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
            DirItem item = describe(it->second);
            item.name = rest;
            visit(item);
            ++it;
            continue;
        }
        const std::string_view name = rest.substr(0, slash);
        visit({.name = name, .is_directory = true});
        // 文字コードで / の次は 0 なので、このディレクトリの中身を一度に飛び越せる
        it = files.lower_bound(prefix + std::string(name) + '0');
    }
    return {};
}

} // namespace hako
```

`MemoryFs`では、内容を指す`std::shared_ptr`が空なら、削除の印とします。新しい表を足さずに済みます。

`code/ch10/src/memory_fs.cpp`（抜粋）：

```cpp
Status MemoryFs::put(const VPath& path, Content content) {
    if (path.view().empty()) {
        return fail(Error::invalid_argument); // 根はディレクトリ
    }
    if (const auto same = files_.find(path.view()); same != files_.end()) {
        same->second = std::move(content);
        return {};
    }
    if (ids_.contains(path.id()) || !can_create(path.view())) {
        return fail(Error::already_exists);
    }
    const auto added = files_.emplace(path.view(), std::move(content)).first;
    ids_.emplace(path.id(), added);
    return {};
}
```

`code/ch10/src/memory_fs.cpp`（抜粋）：

```cpp
Status MemoryFs::write_file(const VPath& path, ByteSpan content) {
    return put(path,
               std::make_shared<const std::vector<std::byte>>(content.begin(), content.end()));
}
```

`code/ch10/src/memory_fs.cpp`（抜粋）：

```cpp
Status MemoryFs::mark_deleted(const VPath& path) {
    return put(path, nullptr);
}
```

`code/ch10/src/memory_fs.cpp`（抜粋）：

```cpp
Result<MemoryFs::Content> MemoryFs::find(PathId path) const {
    const auto it = ids_.find(path);
    if (it == ids_.end()) {
        return fail(Error::not_found);
    }
    const Content& content = it->second->second;
    if (!content) {
        return fail(Error::deleted);
    }
    return content;
}
```

前章まで`write_file`にあった処理を`put`に移し、`write_file`と`mark_deleted`の両方から使います。`stat`と`open`も、共通の`find`を使うように直しました。

`HostDirFs`には、削除の印を入れる方法を用意しません。ディスク上のファイルでどう表すかは、演習3で考えます。

### 段階2：層を重ねる

`code/ch10/include/hako/vfs.hpp`：

```cpp
#pragma once
// ゲームコードから見える、ファイルの入口。仮想パスの先頭部分で、ファイルシステムを選ぶ。
#include "hako/file_system.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hako {

using FileHandle = Handle<struct FileTag>;

// [単一] 同時に1つのスレッドからだけ使える
class Vfs {
public:
    Vfs() = default;
    explicit Vfs(std::shared_ptr<FileSystem> root);

    // atより下を、fsに任せる。atが空なら根。
    // 同じ場所に重ねると、priorityの大きいほうが上になる。同じなら、後から置いたほうが上
    Status mount(const VPath& at, std::shared_ptr<FileSystem> fs, int priority = 0);
    // 開いているファイルは、閉じるまで使い続けられる
    Status unmount(const VPath& at, const FileSystem& fs);

    Result<FileInfo> stat(PathRef path) const;
    Result<FileHandle> open(PathRef path);

    // IDからは場所が分からないので、根に重ねた層だけを探す
    Result<FileInfo> stat(PathId path) const;
    Result<FileHandle> open(PathId path);

    Result<std::size_t> read(FileHandle file, std::uint64_t offset, MutableByteSpan dst);
    Status close(FileHandle file);

    // 名前の順に渡す。一覧のためにメモリを確保する
    Status list(const VPath& dir, DirVisitor visit) const;

private:
    struct Mount {
        std::string at;
        std::shared_ptr<FileSystem> fs;
        int priority;
    };
    struct OpenFile {
        std::shared_ptr<FileSystem> fs; // unmountされても、閉じるまで残す
        Node node;
    };

    // pathの行き先になる場所。なければnullptr
    const std::string* find_place(std::string_view path) const;
    PathId inner_id(const std::string& place, PathRef path) const;

    // placeに重ねた層に、上から順にactionを試す
    template <class Action>
    auto search(const std::string& place, Action action) const
        -> decltype(action(std::declval<const Mount&>()));

    std::vector<Mount> mounts_; // atの長い順。同じ場所なら上の層から
    HandleTable<OpenFile, FileTag> files_;
};

} // namespace hako
```

前章の`resolve`は、行き先を1つに決めて返しました。今度は候補が複数あるので、2つの処理に分けます。`find_place`が場所を決め、`search`がその場所の層を上から順に試します。

`code/ch10/src/vfs.cpp`（抜粋）：

```cpp
template <class Action>
auto Vfs::search(const std::string& place, Action action) const
    -> decltype(action(std::declval<const Mount&>())) {
    for (const Mount& mount : mounts_) {
        if (mount.at != place) {
            continue;
        }
        auto result = action(mount);
        if (result || result.error() != Error::not_found) {
            if (!result && result.error() == Error::deleted) {
                break; // 消えたことになっている。下の層は見ない
            }
            return result; // 見つかったか、I/Oの失敗。失敗を隠して下の層を見せてはいけない
        }
    }
    return fail(Error::not_found);
}
```

4種類の答えの扱いが、ここに集まっています。`stat`と`open`は、層に何を尋ねるかだけを渡します。

`code/ch10/src/vfs.cpp`（抜粋）：

```cpp
Result<FileHandle> Vfs::open(PathRef path) {
    const std::string* place = find_place(path.view());
    if (!place) {
        return fail(Error::not_found);
    }
    const PathId id = inner_id(*place, path);
    return search(*place, [&](const Mount& mount) {
        return mount.fs->open(id).transform(
            [&](Node node) { return files_.insert({mount.fs, node}); });
    });
}
```

層の順序は、マウントするときに決めてしまいます。検索のたびに並べ替えることはありません。

`code/ch10/src/vfs.cpp`（抜粋）：

```cpp
Status Vfs::mount(const VPath& at, std::shared_ptr<FileSystem> fs, int priority) {
    if (!fs) {
        return fail(Error::invalid_argument);
    }
    for (const Mount& mount : mounts_) {
        if (mount.at == at.view() && mount.fs == fs) {
            return fail(Error::already_exists);
        }
    }
    const auto below = std::ranges::find_if(mounts_, [&](const Mount& mount) {
        return mount.at.size() < at.view().size() ||
               (mount.at == at.view() && mount.priority <= priority);
    });
    mounts_.insert(below, {std::string(at.view()), std::move(fs), priority});
    return {};
}
```

同じ場所に複数の層があるので、`unmount`にはどの層を外すのかも渡すようにしました。

`code/ch10/src/vfs.cpp`（抜粋）：

```cpp
Status Vfs::unmount(const VPath& at, const FileSystem& fs) {
    const auto it = std::ranges::find_if(mounts_, [&](const Mount& mount) {
        return mount.at == at.view() && mount.fs.get() == &fs;
    });
    if (it == mounts_.end()) {
        return fail(Error::not_found);
    }
    mounts_.erase(it);
    return {};
}
```

### 段階3：一覧を重ねる

一覧では、すべての層の項目を集めて、同じ名前を1つにまとめます。

`code/ch10/src/vfs.cpp`（抜粋）：

```cpp
Status Vfs::list(const VPath& dir, DirVisitor visit) const {
    struct Item {
        bool is_directory;
        bool is_deleted;
        std::uint64_t size;
    };
    std::map<std::string, Item, std::less<>> items;
    bool found = dir.view().empty(); // 根は、何も置いていなくてもある

    // dirより下にマウントした場所は、途中のディレクトリも含めて、あるように見せる
    for (const Mount& mount : mounts_) {
        const auto below = relative_to(mount.at, dir.view());
        if (!below) {
            continue;
        }
        found = true;
        if (!below->empty()) {
            items.try_emplace(std::string(below->substr(0, below->find('/'))),
                              Item{true, false, 0});
        }
    }
    // 上の層から順に集める。すでにある名前は、上の層のものなので残す
    if (const std::string* place = find_place(dir.view())) {
        const VPath inner = VPath::parse(*relative_to(dir.view(), *place)).value();
        for (const Mount& mount : mounts_) {
            if (mount.at != *place) {
                continue;
            }
            const Status status = mount.fs->list(inner, [&](const DirItem& item) {
                items.try_emplace(std::string(item.name),
                                  Item{item.is_directory, item.is_deleted, item.size});
            });
            if (!status && status.error() != Error::not_found) {
                return status;
            }
            found = found || status.has_value();
        }
    }
    if (!found) {
        return fail(Error::not_found);
    }
    for (const auto& [name, item] : items) {
        if (!item.is_deleted) {
            visit({.name = name, .is_directory = item.is_directory, .size = item.size});
        }
    }
    return {};
}
```

上の層から順に集め、`try_emplace`で「まだない名前だけ」を加えます。削除の印も、いったん普通の項目として加えます。そうすれば、下の層の同じ名前は加えられません。最後に、印の項目だけを飛ばして渡します。

動かしてみます。

```powershell
.\out\msvc\examples\Release\overlay-demo.exe
```

```text
base only
  help.txt   help v1
  map01.txt  map v1
  title.txt  title v1
base + patch + dev
  map01.txt  map (editing)
  title.txt  title v2
```

最初の表のとおりになりました。

## テスト

削除の印は、下の層だけを隠します。さらに上の層でファイルを復活させられることも確かめます。

`code/ch10/tests/overlay_test.cpp`（抜粋）：

```cpp
HAKO_TEST("overlay: a tombstone hides the layers below it") {
    hako::Vfs vfs(layer({"a", "b"}, "base"));
    const auto patch = std::make_shared<hako::MemoryFs>();
    CHECK(patch->mark_deleted(path("a")).has_value());
    CHECK(vfs.mount({}, patch, 1).has_value());
    CHECK_EQ(content(vfs, "a"), std::string("not found"));
    CHECK(vfs.stat("a").error() == Error::not_found);
    CHECK(vfs.open("a"_vp).error() == Error::not_found);
    CHECK_EQ(list(vfs, ""), std::string("b "));

    // さらに上の層で、復活させられる
    CHECK(vfs.mount({}, layer({"a"}, "again"), 2).has_value());
    CHECK_EQ(content(vfs, "a"), std::string("again"));
    CHECK_EQ(list(vfs, ""), std::string("a b "));
}
```

読み書きの失敗が隠れないことは、必ず失敗するファイルシステムを重ねて確かめます。

`code/ch10/tests/overlay_test.cpp`（抜粋）：

```cpp
HAKO_TEST("overlay: an I/O error is not hidden by the layer below") {
    hako::Vfs vfs(layer({"a"}, "base"));
    CHECK(vfs.mount({}, std::make_shared<BrokenFs>()).has_value());
    CHECK(vfs.open("a").error() == Error::io);
    CHECK_EQ(list(vfs, ""), std::string("I/O error"));
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe overlay
```

```text
[ ok ] overlay: the layer with the highest priority wins
[ ok ] overlay: with equal priority the later layer wins
[ ok ] overlay: a tombstone hides the layers below it
[ ok ] overlay: a tombstone can be replaced and removed
[ ok ] overlay: directories are merged
[ ok ] overlay: works below the root, too
[ ok ] overlay: an I/O error is not hidden by the layer below
7 run, 0 failed
```

## 費用を測る

第3章で、存在しないファイルを開こうとする費用を測りました。それが問題になるのが、この章です。本体にしかないファイルは、上のすべての層で「ない」と言われてから見つかります。

本体に1,000個、上の層にそれぞれ100個の別の名前のファイルを置き、本体のファイルを開いて閉じる時間を測りました。「ばらファイル」は、層のディレクトリを上から順に、見つかるまで`std::ifstream`で開いてみる方法です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe overlay --rounds 15
```

| 層の数 | Windows：ばらファイル | Windows：`Vfs` | 参考 WSL2：ばらファイル | 参考 WSL2：`Vfs` |
|---:|---:|---:|---:|---:|
| 1 | 17.8 µs | 18.6 µs | 0.8 µs | 1.1 µs |
| 2 | 31.3 µs | 18.7 µs | 1.3 µs | 1.2 µs |
| 4 | 55.7 µs | 18.7 µs | 2.2 µs | 1.1 µs |
| 8 | 106.7 µs | 18.9 µs | 4.0 µs | 1.2 µs |

環境は第3章と同じで、1ファイル当たりの時間を15周測った中央値です。中身は読んでいません。

ばらファイルを直接試す方法は、Windowsでは層が1枚増えるたびに約13マイクロ秒ずつ遅くなりました。`Vfs`では、ほとんど変わりません。`HostDirFs`が最初に一覧を作ってあるので、「ない」という答えがメモリ上の表だけで出るからです。層が1枚だけなら、一覧を持たないばらファイルのほうが少し速いことも分かります。

どの層にもないファイルを探す時間は、Windowsで1層のとき約18ナノ秒、8層のとき約73ナノ秒でした。1層ごとに約8ナノ秒ずつ増えています。小さな数字ですが、層の数に比例することは変わりません。層の数によらず1回の検索で済ませる方法は、第26章で作ります。

## 設計を振り返る

**層を1つずつ尋ねる方式は、付け外しに強い方式です。** 層を外しても、ほかの層には何の処理も要りません。modを頻繁に切り替える開発中なら、第26章の方式よりこちらが向いています。

**ファイルとディレクトリの名前がぶつかると、不自然な見え方になります。** 上の層に`a`というファイル、下の層に`a/b`というファイルがあると、一覧には`a`がファイルとして現れますが、`a/b`も開けます。第26章では、ぶつかる名前に必ず削除の印が付くように、パッチを自動で作ります。

**中身が全部消えたディレクトリは、空のディレクトリとして見えます。** `ui`の中のファイルすべてに削除の印を付けても、`ui`という名前は一覧に残ります。消すには、一覧を作るたびに下の階層まで調べる必要があり、費用に見合いません。

これで、名前からファイルを見つける仕組みがそろいました。ただし、本物のデータはまだ、ばらばらのファイルとして置かれています。第3部では反対側から、つまり1個の大きなファイルの中のバイト列から組み立てていきます。

## 演習

1. **確認**：本体に`a`、`b`、`c`があります。優先度10の層には、`a`への削除の印と`b`があります。優先度20の層には、`a`と、`c`への削除の印があります。それぞれ、どの層のものが見えますか。
2. **改造**：重ねた結果として見えているファイルだけを、1個の`MemoryFs`に写す関数`flatten`を作ってください。
3. **設計**：`HostDirFs`に削除の印を入れられるようにします。ディスク上のファイルで、どう表しますか。その表し方は、本物のファイルの名前とぶつかりませんか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linuxカーネルの文書：Overlay Filesystem](https://docs.kernel.org/filesystems/overlayfs.html)（削除の印に当たるものを、whiteoutと呼んでいる）
