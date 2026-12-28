# 第9章　マウントテーブル

## この章で作るもの

前章までで、`MemoryFs`と`HostDirFs`という2種類のファイルシステムができました。しかし、`Vfs`が持てるのは1個だけです。

ゲームには、性質の違うデータがいくつもあります。アセットは読むだけ、セーブデータは書き込みも必要、DLCは途中から増えます。この章では、それらを1つの名前の空間に並べます。`save/slot1.txt`ならセーブデータ、`dlc/winter/map.bin`ならDLC、というように、パスの先頭を見て行き先を選びます。

## 問題：入口を分けると、ハンドルを取り違える

ファイルシステムが2個あるなら、`Vfs`も2個作ればよさそうに見えます。`code/ch09/examples/two_vfs.cpp`で試しました。アセット用の`Vfs`で`title.txt`を、セーブデータ用の`Vfs`で`slot1.txt`を開き、アセット用のハンドルを両方の`Vfs`に渡します。

```powershell
.\out\msvc\examples\Release\two-vfs.exe
```

```text
two entrances, right one: HAKO QUEST
two entrances, wrong one: level 7
one entrance, title.txt: HAKO QUEST
one entrance, save/slot1.txt: level 7
```

2行目が間違いです。`title.txt`のハンドルをセーブデータ用の`Vfs`に渡したら、エラーにならず、別のファイルの中身が返ってきました。

第6章のハンドルは、番号と世代の組です。表が2つあれば、どちらの表でも最初のハンドルは{0, 1}になります。世代は「同じ表の中での使い回し」は見分けますが、「どの表のものか」は見分けません。

呼び出す側にも負担がかかります。すべてのコードが、どのファイルがどちらの入口にあるかを知っていなければなりません。

3行目以降は、この章で作る仕組みの結果です。入口が1つなら、表も1つなので、取り違えようがありません。

## 考え方：パスの先頭で行き先を決める

**マウント（mount）**は、ファイルシステムを、仮想パスのある場所の下に組み込むことです。どこに何を組み込んだかの一覧を、**マウントテーブル（mount table）**と呼びます。

| 場所 | ファイルシステム |
|---|---|
| `dlc/winter` | 冬のDLC |
| `save` | セーブデータ |
| （根） | アセット |

`dlc/winter/map.bin`を開くときは、場所の文字列が先頭に一致する行を探し、残りの`map.bin`を、その行のファイルシステムに渡します。

根は、すべてのパスの先頭に一致します。複数の行が一致したら、**最も長いもの**を選びます。表を長い順に並べておけば、最初に一致した行が答えです。

ここで、間違えやすい点が2つあります。

**名前の途中で切ってはいけません。** `saved`は`save`で始まりますが、`save`の下にあるファイルではありません。一致した部分の次の文字が`/`であることも確かめます。

**深いほうになければ、そこで終わりです。** アセットの中に`save/hidden`があっても、`save`に別のファイルシステムを組み込んだら見えなくなります。見つからないときに浅いほうも探すと、セーブデータを消したはずなのに、アセットに紛れ込んだ同名のファイルが読まれる、という分かりにくい動作になります。

### PathIdだけでは、行き先が分からない

第5章では「文字列を捨てて、64ビットの数値だけで探す」と決めました。ところが、行き先を選ぶには文字列が必要です。`dlc/winter/map.bin`のハッシュから、`map.bin`のハッシュを計算することもできません。

解決策を3つ考えました。

| 案 | 良い点 | 困る点 |
|---|---|---|
| マウントするときに、全ファイルのIDの表を作る | 検索が1回で済む | メモリを使う。後からファイルが増えるセーブデータに合わない |
| 組み込む場所を、ファイルシステムに教えておく | IDだけで済む | アーカイブが、計算済みの表をそのまま使えなくなる |
| 文字列も一緒に渡す | 仕組みが単純 | 残りの部分のハッシュを、実行時に計算する |

本書は3番目を選びます。決め手は第5章の測定です。約45文字のハッシュの計算は6ナノ秒でした。ファイルを開く費用に比べれば無視できます。しかも、計算が必要なのは、根以外に組み込んだ場所だけです。最も数の多いアセットは根に置くので、コンパイル時に計算した値をそのまま使えます。

## 実装

`code/ch09`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/vpath.hpp` | `PathRef`を追加 |
| `include/hako/vfs.hpp`、`src/vfs.cpp` | マウントテーブル |
| `tests/vfs_test.cpp` | テストを追加 |
| `examples/two_vfs.cpp` | 冒頭の実験 |
| `bench/mount_cost.*` | 検索の費用の測定 |

### 段階1：文字列とIDを一緒に渡す

`code/ch09/include/hako/vpath.hpp`（抜粋）：

```cpp
// パスの文字列と、計算済みのIDの組。文字列は借りているだけなので、引数として渡すときだけ使う
class PathRef {
public:
    // 文字列リテラルからは、コンパイル時に作る。正規化されていなければコンパイルエラー
    template <std::size_t N>
    consteval PathRef(const char (&text)[N]) : text_(text, N - 1), id_(path_id(text_)) {
        if (!is_normalized(text_)) {
            throw "the path literal is not normalized";
        }
    }
    PathRef(const VPath& path) : text_(path.view()), id_(path.id()) {}

    constexpr std::string_view view() const { return text_; }
    constexpr PathId id() const { return id_; }

private:
    std::string_view text_;
    PathId id_;
};
```

文字列リテラルから作るコンストラクターには`consteval`が付いています。そのため、次のように書くだけで、検査とハッシュの計算がコンパイル時に終わります。

`code/ch09/examples/two_vfs.cpp`（抜粋）：

```cpp
    const auto title = asset_vfs.open("title.txt").value();
```

`_vp`を書き忘れる心配がなくなり、間違ったパスはコンパイルエラーになります。引数の型を`const char (&)[N]`にしているのは、文字列リテラルの長さをコンパイル時に知るためです。

`PathRef`は文字列を借りているだけです。`VPath`の一時オブジェクトから作った`PathRef`を変数に取っておくと、元の文字列が消えた後に使ってしまいます。引数の型としてだけ使います。

### 段階2：マウントテーブル

`code/ch09/include/hako/vfs.hpp`：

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

    // atより下を、fsに任せる。atが空なら根。同じ場所に2つは置けない
    Status mount(const VPath& at, std::shared_ptr<FileSystem> fs);
    // 開いているファイルは、閉じるまで使い続けられる
    Status unmount(const VPath& at);

    Result<FileInfo> stat(PathRef path) const;
    Result<FileHandle> open(PathRef path);

    // IDからは場所が分からないので、根に置いたファイルシステムだけを探す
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
    };
    struct Target {
        const Mount* mount;
        std::string_view inner; // mountの中でのパス
    };
    struct OpenFile {
        std::shared_ptr<FileSystem> fs; // unmountされても、閉じるまで残す
        Node node;
    };

    Result<Target> resolve(std::string_view path) const;
    Result<FileHandle> open_in(const Mount& mount, PathId inner);

    std::vector<Mount> mounts_; // atの長い順
    HandleTable<OpenFile, FileTag> files_;
};

} // namespace hako
```

`open`と`stat`には、`PathRef`を受け取る版と、`PathId`を受け取る版があります。レベルデータの中に「使うテクスチャのID」だけが書いてあるような場合は、文字列がありません。その場合に備えて`PathId`の版も残しますが、**探すのは根のファイルシステムだけ**です。

`OpenFile`は、ファイルシステムを`std::shared_ptr`で持ちます。DLCを取り外しても、開いたままのファイルが残っていれば、閉じるまで読み続けられます。

`code/ch09/src/vfs.cpp`（抜粋）：

```cpp
// pathがdirより下にあれば、dirを除いた残り。dirそのものなら空文字列。どちらでもなければnullopt
std::optional<std::string_view> relative_to(std::string_view path, std::string_view dir) {
    if (dir.empty()) {
        return path;
    }
    if (!path.starts_with(dir)) {
        return std::nullopt;
    }
    if (path.size() == dir.size()) {
        return std::string_view();
    }
    if (path[dir.size()] != '/') {
        return std::nullopt; // dirがuiで、pathがuix/aのような場合
    }
    return path.substr(dir.size() + 1);
}
```

`code/ch09/src/vfs.cpp`（抜粋）：

```cpp
Status Vfs::mount(const VPath& at, std::shared_ptr<FileSystem> fs) {
    if (!fs) {
        return fail(Error::invalid_argument);
    }
    if (std::ranges::find(mounts_, at.view(), &Mount::at) != mounts_.end()) {
        return fail(Error::already_exists);
    }
    const auto shorter = std::ranges::find_if(
        mounts_, [&](const Mount& mount) { return mount.at.size() < at.view().size(); });
    mounts_.insert(shorter, {std::string(at.view()), std::move(fs)});
    return {};
}
```

表が短い配列であることに注目してください。マウントする場所は、普通は数個です。長い順に並べた配列を先頭から見るだけで足ります。

`code/ch09/src/vfs.cpp`（抜粋）：

```cpp
// 長い順に並んでいるので、最初に当てはまったものが、最も深い場所にある
Result<Vfs::Target> Vfs::resolve(std::string_view path) const {
    for (const Mount& mount : mounts_) {
        if (const auto inner = relative_to(path, mount.at)) {
            return Target{&mount, *inner};
        }
    }
    return fail(Error::not_found);
}
```

`code/ch09/src/vfs.cpp`（抜粋）：

```cpp
Result<FileHandle> Vfs::open(PathRef path) {
    return resolve(path.view()).and_then([&](Target target) {
        const bool at_root = target.mount->at.empty();
        return open_in(*target.mount, at_root ? path.id() : path_id(target.inner));
    });
}
```

### 段階3：一覧にマウントした場所を混ぜる

`dlc/winter`にDLCを組み込んだとき、根の一覧には`dlc`が見えるべきです。ところが、アセットのファイルシステムは`dlc`を知りません。そこで、`Vfs::list`が、ファイルシステムから受け取った項目に、マウントした場所の名前を加えます。

`code/ch09/src/vfs.cpp`（抜粋）：

```cpp
Status Vfs::list(const VPath& dir, DirVisitor visit) const {
    struct Item {
        bool is_directory;
        std::uint64_t size;
    };
    std::map<std::string, Item, std::less<>> items;
    bool found = dir.view().empty(); // 根は、何も置いていなくてもある

    if (const auto target = resolve(dir.view())) {
        const VPath inner = VPath::parse(target->inner).value();
        const Status status = target->mount->fs->list(inner, [&](const DirItem& item) {
            items.insert_or_assign(std::string(item.name), Item{item.is_directory, item.size});
        });
        if (!status && status.error() != Error::not_found) {
            return status;
        }
        found = found || status.has_value();
    }
    // dirより下にマウントした場所は、途中のディレクトリも含めて、あるように見せる
    for (const Mount& mount : mounts_) {
        const auto below = relative_to(mount.at, dir.view());
        if (!below) {
            continue;
        }
        found = true;
        if (!below->empty()) {
            const std::string_view name = below->substr(0, below->find('/'));
            items.insert_or_assign(std::string(name), Item{true, 0});
        }
    }
    if (!found) {
        return fail(Error::not_found);
    }
    for (const auto& [name, item] : items) {
        visit({name, item.is_directory, item.size});
    }
    return {};
}
```

いったん`std::map`に集めるので、結果は必ず名前の順になります。同じ名前があれば、マウントした場所を優先します。ここではメモリを確保しますが、一覧はゲームの実行中に何度も呼ぶ操作ではないので、分かりやすさを選びました。

## テスト

行き先の選び方を、紛らわしい名前で確かめます。`memory`は、名前と同じ内容のファイルを並べた`MemoryFs`を作る、テスト用の関数です。

`code/ch09/tests/vfs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("mount: the deepest mount point wins") {
    hako::Vfs vfs;
    // 置く順番によらず、深いほうが選ばれる
    CHECK(vfs.mount(path("save"), memory({"slot1", "auto/slot1"})).has_value());
    CHECK(vfs.mount(VPath(), memory({"title", "save/hidden", "saved"})).has_value());
    CHECK(vfs.mount(path("save/auto"), memory({"slot2"})).has_value());

    CHECK_EQ(content(vfs, "title"), std::string("title"));
    CHECK_EQ(content(vfs, "save/slot1"), std::string("slot1"));
    CHECK_EQ(content(vfs, "save/auto/slot2"), std::string("slot2"));
    CHECK_EQ(content(vfs, "saved"), std::string("saved")); // saveで始まるだけの別の名前
    // 深いほうになければ、浅いほうにあっても見えない
    CHECK_EQ(content(vfs, "save/hidden"), std::string("not found"));
    CHECK_EQ(content(vfs, "save/auto/slot1"), std::string("not found"));
    CHECK_EQ(content(vfs, "save"), std::string("not found"));
    CHECK_EQ(vfs.stat("save/slot1")->size, 5u);
}
```

取り外した後も、開いたファイルが読めることを確かめます。

`code/ch09/tests/vfs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("mount: open files survive an unmount") {
    hako::Vfs vfs;
    CHECK(vfs.mount(path("dlc"), memory({"map"})).has_value());
    const auto file = vfs.open("dlc/map").value();
    CHECK(vfs.unmount(path("dlc")).has_value());
    CHECK(vfs.open("dlc/map").error() == Error::not_found);
    std::array<std::byte, 3> buffer{};
    CHECK_EQ(vfs.read(file, 0, buffer).value(), 3u);
    CHECK(vfs.close(file).has_value());
    CHECK(vfs.unmount(path("dlc")).error() == Error::not_found);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe mount
```

```text
[ ok ] mount: the deepest mount point wins
[ ok ] mount: a path id searches only the root
[ ok ] mount: open files survive an unmount
[ ok ] mount: wrong arguments are rejected
[ ok ] mount: listings show the mount points
5 run, 0 failed
```

## 費用を測る

マウントした数によって、ファイルを探す時間がどう変わるかを測りました。メモリ上のファイル1個の`stat`なので、行き先を選ぶ費用だけがよく見えます。

```powershell
.\out\msvc\bench\Release\hako-bench.exe mount-cost
```

| 探し方 | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| 根のファイル、ほかのマウントなし | 13.1 ns | 7.3 ns |
| 根のファイル、ほかに4か所 | 16.8 ns | 14.9 ns |
| 根のファイル、ほかに16か所 | 45.0 ns | 45.8 ns |
| `dlc/pack_00`の下のファイル、16か所 | 21.7 ns | 17.0 ns |
| 根のファイル、`PathId`で探す | 2.6 ns | 1.6 ns |

環境は第3章と同じで、2万回をまとめて測って割った値の、15回の中央値です。`dlc/pack_00`は表の先頭にあるので、最も有利な場合です。

根のファイルは、表の最後にあるため、マウントが増えるほど遅くなります。それでも16か所で約45ナノ秒です。ファイルを1個開く約30マイクロ秒と比べれば、600分の1ほどです。何千か所もマウントするなら別の構造が必要ですが、その予定はありません。

## 設計を振り返る

**接頭辞を文字列で比べる方式は、場所が少ないときに限って正解です。** OSのファイルシステムは、パスを`/`で区切り、ディレクトリを1段ずつたどりながら行き先を切り替えます。シンボリックリンクや権限の検査が途中に挟まるなら、そうするしかありません。本書にはどちらもないので、文字列の比較で済みます。

**マウントと取り外しは、読み込みと同時には行えません。** 表を変更している途中で別のスレッドが検索すると壊れるからです。この制約は第34章でも残し、「マウントは読み込みを止めてから行う」と決めます。

**1つの場所には、1個のファイルシステムしか置けません。** パッチで一部のファイルだけを差し替えたいときに困ります。次の章で解消します。

## 演習

1. **確認**：根、`a`、`a/b`の3か所にマウントしてあります。`a/b`、`a/bc`、`a/b/c`、`ab`を開こうとすると、それぞれどのファイルシステムに、どんなパスが渡されますか。
2. **改造**：スコープを抜けると自動的に取り外す`ScopedMount`を作ってください。テストの中で一時的にファイルを差し替える場面を想定します。
3. **設計**：セーブデータをプレイヤーごとに分けることになりました。`save`のマウント先を切り替える方法と、`save/player1`のようにパスで分ける方法を比べてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linuxカーネルの文書：Overview of the Linux Virtual File System](https://docs.kernel.org/filesystems/vfs.html)
- [cppreference：consteval](https://en.cppreference.com/w/cpp/language/consteval)
