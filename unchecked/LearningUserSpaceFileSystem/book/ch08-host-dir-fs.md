# 第8章　HostDirFsと、OSごとのファイル名の違い

## この章で作るもの

前章の`MemoryFs`は、プログラムが自分で入れたデータしか読めません。開発中のゲームが読みたいのは、アーティストが保存したばかりの画像や、いま書き換えたスクリプトです。

この章では、ホストのディレクトリを仮想パスで読む`HostDirFs`を作ります。アセットを1個直すたびにアーカイブを作り直さなくても、ゲームで確認できるようになります。

## 問題：文字列をつなぐだけでは足りない

いちばん簡単な実装は、ディレクトリの名前と仮想パスを`/`でつなぎ、そのまま開くことです。

```text
D:/game/assets  +  ui/hero.png  →  D:/game/assets/ui/hero.png
```

これには問題が3つあります。

**1. 間違った名前でも開けてしまう。** 第5章の実験を思い出してください。実際のファイルが`Hero.png`でも、Windowsでは`hero.png`で開けます。Linuxでは開けません。間違いに気づくのは、ほかの環境に持っていった日です。

**2. `PathId`から名前に戻せない。** `Vfs::open`が受け取るのは64ビットの数値だけです。つなぐべき文字列がありません。

**3. 一覧の順序が決まっていない。** `code/ch08/examples/list_order.cpp`は、`zebra`、`Apple`、`mango`、`banana`、`Cherry`の順にファイルを作り、`std::filesystem::directory_iterator`で並べます。

```powershell
.\out\msvc\examples\Release\list-order.exe
```

| 環境 | 結果 |
|---|---|
| Windows（NTFS） | `Apple banana Cherry mango zebra` |
| Linux（WSL2、ext4） | `zebra Cherry Apple mango banana` |

NTFSでは名前の順に見えますが、大文字と小文字を区別しない順です。ext4では、名前の順でも作った順でもありません。この順序は、標準C++では未規定です。順序に頼るプログラムは、環境を変えると動きが変わります。

## 考え方：最初に一覧を作る

3つの問題は、1つの方法でまとめて解決できます。**マウントする前に、ディレクトリの中を全部調べて、仮想パスの一覧を作っておく**ことです。

```mermaid
flowchart LR
    A["ホストのファイルを<br/>全部調べる"] --> B["名前をUTF-8に直し、<br/>VPath::parseで検査する"]
    B --> C["パスの順に並べる"]
    C --> D["同居できない組を除く"]
    D --> E["PathIdから<br/>ホストのパスを引く表"]
    B -->|使えない名前| R["報告"]
    D -->|除いたもの| R
```

- 検索は、一覧の中の名前と完全に一致するかどうかで決まります。Windowsでも、`hero.png`では`Hero.png`が見つかりません
- `PathId`からホストのパスを引けます
- 並べ替えるので、順序はどの環境でも同じです

### 使えない名前は、黙って無視しない

第5章で決めた規則に合わないファイルは、一覧に入れません。しかし、黙って無視すると「ファイルはあるのに読めない」という、最も分かりにくい不具合になります。何を、なぜ除いたのかを、必ず報告できるようにします。

大文字と小文字だけが違う2つのファイルは、Linuxでは両方置けます。この場合は、文字コードの順で先に来るほうを残します。どちらを残すかより、**毎回同じほうが残る**ことが大切です。並べ替える前に選ぶと、列挙の順序しだいで結果が変わってしまいます。

### 一覧が古くなったら

一覧を作った後にも、ファイルは変わります。変わり方によって扱いを分けます。

| 変化 | 動作 |
|---|---|
| 内容の編集 | 次に開いたときに反映される。サイズは毎回ホストに聞く |
| 削除 | 開くときに`not_found`になる |
| 追加、名前の変更 | `rescan`を呼ぶまで反映されない |

追加を自動で見つけるには、OSの監視機能が必要です。標準C++にはないので、手動にします。ゲームの開発用メニューに「再読み込み」を置き、そこから`rescan`を呼ぶような使い方を想定しています。

## 実装

`code/ch08`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/host_dir_fs.hpp`、`src/host_dir_fs.cpp` | `HostDirFs` |
| `tests/host_dir_fs_test.cpp` | テスト |
| `examples/list_order.cpp` | 冒頭の実験 |
| `bench/host_dir.*` | 費用の測定 |

### 段階1：外から見た形

`code/ch08/include/hako/host_dir_fs.hpp`：

```cpp
#pragma once
// ホストのディレクトリを、仮想パスで読めるようにする。開発中のばらファイル用。
#include "hako/file_system.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hako {

// 仮想パスにできず、見えないことにしたファイル
struct SkippedFile {
    std::string path; // rootからの相対パス。表示用
    std::string reason;
};

// [単一] 同時に1つのスレッドからだけ使える
class HostDirFs : public FileSystem {
public:
    // rootの下を調べて一覧を作る。skippedを渡すと、見えないファイルとその理由を受け取れる
    static Result<std::shared_ptr<HostDirFs>> create(const std::filesystem::path& root,
                                                     std::vector<SkippedFile>* skipped = nullptr);

    // 一覧を作り直す。createの後に追加、削除されたファイルは、これを呼ぶまで反映されない。
    // 失敗したら、前の一覧が残る
    Status rescan(std::vector<SkippedFile>* skipped = nullptr);

    Result<FileInfo> stat(PathId path) const override;
    Result<Node> open(PathId path) override;
    Result<std::size_t> read(Node node, std::uint64_t offset, MutableByteSpan dst) override;
    void close(Node node) override;
    Status list(const VPath& dir,
                DirVisitor visit) const override; // サイズは一覧を作った時点のもの

private:
    struct File {
        std::filesystem::path host_path;
        std::uint64_t size = 0;
    };
    using Files = std::map<std::string, File, std::less<>>;

    explicit HostDirFs(std::filesystem::path root) : root_(std::move(root)) {}

    std::filesystem::path root_;
    Files files_;
    std::map<PathId, const File*> ids_;
    HandleTable<std::ifstream, NodeTag> open_;
};

} // namespace hako
```

コンストラクターは公開せず、`create`から作ります。ディレクトリがなければ失敗しますが、コンストラクターは`Result`を返せないからです。

`std::filesystem::path`が現れるのは、`create`の引数と`File`の中だけです。仮想パスとホストのパスを行き来する処理は、このクラスに閉じ込められています。

### 段階2：一覧を作る

`code/ch08/src/host_dir_fs.cpp`（抜粋）：

```cpp
Status HostDirFs::rescan(std::vector<SkippedFile>* skipped) {
    const auto skip = [&](std::string path, std::string reason) {
        if (skipped) {
            skipped->push_back({std::move(path), std::move(reason)});
        }
    };

    // 1. ホストのファイルを調べ、仮想パスにできるものを集める
    std::vector<std::pair<VPath, File>> found;
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(root_, ec);
    for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec)) {
            continue;
        }
        const std::filesystem::path relative = it->path().lexically_relative(root_);
        const auto name = to_utf8(relative);
        if (!name) {
            skip("(unprintable name)", "not convertible to UTF-8");
            continue;
        }
        auto path = VPath::parse(*name);
        if (!path) {
            skip(*name, std::string(to_string(path.error().issue)));
            continue;
        }
        const std::uint64_t size = it->file_size(file_ec);
        if (file_ec) {
            skip(*name, "cannot read the size");
            continue;
        }
        found.emplace_back(std::move(*path), File{it->path(), size});
    }
    if (ec) {
        return fail(Error::io);
    }

    // 2. 並べ替えてから、同居できない組を除く。順序を決めないと、残るほうが環境で変わる
    std::ranges::sort(found, {}, [](const auto& file) { return file.first.view(); });
    std::vector<VPath> paths;
    for (const auto& file : found) {
        paths.push_back(file.first);
    }
    while (const auto conflict = find_conflict(paths)) {
        const auto second = static_cast<std::ptrdiff_t>(conflict->second);
        skip(std::string(paths[conflict->second].view()), describe(conflict->kind));
        paths.erase(paths.begin() + second);
        found.erase(found.begin() + second);
    }

    // 3. 全部できてから、古い一覧と入れ替える
    files_.clear();
    ids_.clear();
    for (auto& [path, file] : found) {
        const auto added = files_.emplace(path.view(), std::move(file)).first;
        ids_.emplace(path.id(), &added->second);
    }
    return {};
}
```

`recursive_directory_iterator`は、`++`で進めるとエラーのときに例外を投げます。`increment(ec)`なら、`ec`に理由が入ります。

名前をUTF-8に直す部分は、別の関数にしました。

`code/ch08/src/host_dir_fs.cpp`（抜粋）：

```cpp
// ホストの相対パスをUTF-8に直す。OSの文字コードから変換できない名前ならnullopt
std::optional<std::string> to_utf8(const std::filesystem::path& path) {
    try {
        const std::u8string text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
```

Windowsはファイル名をUTF-16で、LinuxとmacOSはバイト列で持っています。`generic_u8string`は、それをUTF-8に直し、区切りも`/`にそろえます。ところが、Windowsのファイル名には、文字として成り立たないUTF-16も使えます。変換できないときは例外が飛ぶので、ここで受け止めます。Linuxでは変換が行われず、壊れたバイト列がそのまま返ることがありますが、それは次の`VPath::parse`が見つけます。

例外を使わない方針の本書で`try`が出てくるのは、このように、標準ライブラリに例外を投げない版がない場合だけです。

### 段階3：開いて読む

`code/ch08/src/host_dir_fs.cpp`（抜粋）：

```cpp
Result<Node> HostDirFs::open(PathId path) {
    const auto it = ids_.find(path);
    if (it == ids_.end()) {
        return fail(Error::not_found);
    }
    std::ifstream file(it->second->host_path, std::ios::binary);
    if (!file) {
        const auto size = host_file_size(it->second->host_path);
        return fail(size ? Error::io : size.error());
    }
    return open_.insert(std::move(file));
}
```

`code/ch08/src/host_dir_fs.cpp`（抜粋）：

```cpp
Result<std::size_t> HostDirFs::read(Node node, std::uint64_t offset, MutableByteSpan dst) {
    std::ifstream* file = open_.get(node);
    if (!file) {
        return fail(Error::stale_handle);
    }
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        return std::size_t{0};
    }
    file->clear(); // 前回、末尾に届いていると、その印が残っている
    file->seekg(static_cast<std::streamoff>(offset));
    file->read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(dst.size()));
    if (file->bad() || (file->fail() && !file->eof())) {
        return fail(Error::io);
    }
    return static_cast<std::size_t>(file->gcount());
}
```

`std::ifstream`は、一度末尾に届くと「末尾に届いた」という印が残り、その後の読み込みがすべて失敗します。前の位置に戻って読む場合に備え、`clear`で印を消します。

`std::fopen`ではなく`std::ifstream`を使うのには理由があります。第3章で見たように、MSVCでは大きな読み込みで`std::fopen`のほうが速い結果でした。しかし、`std::fopen`が受け取るのは`char`の文字列だけです。Windowsでは、これがシステムの文字コードとして解釈されるため、日本語などを含む名前を確実には開けません。`std::ifstream`には、`std::filesystem::path`をそのまま渡せます。開発中に使う機能なので、速さより、どの名前でも開けることを選びました。

開いたファイルの表は`HandleTable<std::ifstream, NodeTag>`です。`std::ifstream`はコピーできませんが、ムーブはできます。第6章の`HandleTable`が、ムーブだけできる型を扱えるようにしてあったのは、このためです。

## テスト

OSによって結果が変わってはいけない動作を確かめます。

`code/ch08/tests/host_dir_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("host dir: case must match on every platform") {
    const TempDir dir("host-dir-case");
    CHECK(dir.write("ui/Hero.png", "x"));
    const auto fs = hako::HostDirFs::create(dir.root).value();
    CHECK(fs->open("ui/Hero.png"_vp).has_value());
    CHECK(fs->open("ui/hero.png"_vp).error() == Error::not_found);
}
```

使えない名前のテストは少し複雑です。作れる名前そのものが、環境によって違うからです。

`code/ch08/tests/host_dir_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("host dir: files that cannot have a virtual path are reported") {
    const TempDir dir("host-dir-skip");
    CHECK(dir.write("good.txt", "x"));
    CHECK(dir.write(u8"か\u3099.txt", "x")); // 分解した形の「が」
    std::size_t expected = 1;
    if constexpr (std::is_same_v<std::filesystem::path::value_type, wchar_t>) {
        // 組になっていないサロゲート。UTF-8に直せない
        expected += dir.write(std::filesystem::path(std::u16string(1, char16_t{0xD800})), "x");
    } else {
        expected += dir.write(std::filesystem::path("\xFF"), "x"); // UTF-8として読めない
    }
    if (dir.write("Case.txt", "x") && !std::filesystem::exists(dir.root / "case.txt")) {
        CHECK(dir.write("case.txt", "x")); // 大文字と小文字を区別する環境でだけ、2個になる
        ++expected;
    }

    std::vector<hako::SkippedFile> skipped;
    const auto fs = hako::HostDirFs::create(dir.root, &skipped).value();
    CHECK(fs->stat("good.txt"_vp).has_value());
    CHECK(fs->stat("Case.txt"_vp).has_value()); // 文字コードの順で先のほうが残る
    CHECK_EQ(skipped.size(), expected);
    CHECK(std::ranges::any_of(skipped, [](const hako::SkippedFile& file) {
        return file.reason == to_string(hako::PathIssue::decomposed);
    }));
}
```

`_WIN32`のようなマクロで分ける代わりに、`std::filesystem::path`の文字の型や、実際に作ってみた結果で判断しています。「どのOSか」ではなく「何ができるか」を調べれば、まだ知らない環境でも正しく動く見込みが高まります。

```powershell
.\out\msvc\tests\Release\hako-tests.exe "host dir"
```

```text
[ ok ] host dir: reads loose files through the vfs
[ ok ] host dir: reads backwards and past the end
[ ok ] host dir: case must match on every platform
[ ok ] host dir: files that cannot have a virtual path are reported
[ ok ] host dir: edits are visible, new files need a rescan
[ ok ] host dir: lists directories
[ ok ] host dir: the root must be a directory
7 run, 0 failed
```

## 費用を測る

`HostDirFs`を通すと、どれくらい遅くなるでしょうか。第3章と同じ16 KiBのファイル1,000個で、`std::ifstream`を直接使う場合と比べました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe host-dir --rounds 15
```

| 処理（1ファイル当たり） | Windows（MSVC） | 参考：WSL2（GCC） |
|---|---:|---:|
| `ifstream`で開く、読む、閉じる | 31.0 µs | 2.6 µs |
| `HostDirFs`で開く、読む、閉じる | 32.3 µs | 3.2 µs |
| `ifstream`で、存在しないファイルを開く | 10.4 µs | 0.44 µs |
| `HostDirFs`で、存在しないファイルを開く | 0.017 µs | 0.008 µs |
| 一覧を作る（`rescan`） | 2.6 µs | 2.1 µs |

環境は第3章と同じで、ページキャッシュに載った状態です。15周の中央値を示しました。

ファイルを読む費用は、Windowsで約4%、WSL2で約2割増えました。増えた時間は、どちらも1ファイル当たり1マイクロ秒前後です。表を引き、ハンドルを作り、位置を合わせる処理が加わったためです。

存在しないファイルは、Windowsで約600倍速く「ない」と分かるようになりました。OSに聞かずに、メモリ上の表だけで答えられるからです。この差は、第10章で何層も重ねるときに効いてきます。

引き換えに、最初に一覧を作る時間がかかります。この測定では1,000個で約2.6ミリ秒でした。ただし、これはページキャッシュに載った状態の値です。起動した直後は、もっと長くかかる可能性があります。

## 設計を振り返る

**一覧を作らず、開くたびに実際の名前を調べる方法もあります。** ディレクトリを読んで、大文字と小文字まで一致するかを確かめれば、起動時の費用はなくなります。数十万個のファイルから数個しか使わないツールなら、そのほうが勝ちます。

**`HostDirFs`は開発用です。** 出荷するゲームでは、ばらファイルではなくアーカイブを使います。第3章で測ったとおり、ファイルを1個ずつ開く費用は、`HostDirFs`を通しても変わらないからです。

残っている制約です。

- 書き込みはできません。ツールがホストのファイルを直接書き、`HostDirFs`はそれを読む側に回ります
- ディレクトリへのシンボリックリンクの中は調べません。循環していると終わらなくなるためです
- 編集の途中のファイルを開くと、書きかけの内容が見えることがあります

## 演習

1. **確認**：`rescan`の手順2で、並べ替えを省いたとします。Linuxに`Case.txt`と`case.txt`があるとき、何が起こりえますか。
2. **改造**：`ui/hero.png`が見つからなかったとき、大文字と小文字だけが違うファイルを探して「`ui/Hero.png`のことですか」と教える関数`suggest`を、`Vfs`の`list`だけを使って作ってください。
3. **設計**：アーティストが保存した画像を、ゲームが自動で読み直すようにしたいとします。標準C++だけで実現するなら、いつ、何を調べますか。その費用はどれくらいになりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::filesystem::directory_iterator](https://en.cppreference.com/w/cpp/filesystem/directory_iterator)（列挙の順序は未規定）
- [cppreference：std::basic_ifstream のコンストラクター](https://en.cppreference.com/w/cpp/io/basic_ifstream/basic_ifstream)
- [Microsoft Learn：fopen](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/fopen-wfopen)
