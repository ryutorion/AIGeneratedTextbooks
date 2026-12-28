# 第17章　アーカイブ作成ツールと再現可能なビルド

## この章で作るもの

前章の`ArchiveWriter`を使うには、C++のコードを書く必要がありました。

この章では、ディレクトリを指定するだけでアーカイブを作れるツール`hako-pack`を作ります。そのとき、同じ入力からは、いつ、どのパソコンで作っても、1バイトも違わないアーカイブができるようにします。

## 問題：同じファイルから、違うアーカイブができる

7個の小さなファイルを作り、2通りの順序でアーカイブに入れてみます。1つは、`std::filesystem::directory_iterator`が返した順です。もう1つは、パスの順に並べ替えた順です。

```powershell
.\out\msvc\examples\Release\pack-order.exe
```

Windows（NTFS）：

```text
as listed: id 873e3c8aba604c77, first file 10
sorted   : id 5c91956d2a482382, first file 10
```

Linux（WSL2、ext4）：

```text
as listed: id 820f22537d1a934a, first file zebra
sorted   : id 5c91956d2a482382, first file 10
```

`id`は、目次のハッシュです。並べ替えたほうは2つの環境で一致しました。列挙された順のままだと、ファイルの内容は同じなのに、違うアーカイブになっています。第8章で見たとおり、列挙の順序は決まっていないからです。

中身が同じなら動作に違いはありません。それでも困ることがあります。

- **配布量が増える。** ストアの配信機構は、前の版と違う部分だけを送ります。並びが変わると、変更していないファイルも「違う部分」になります
- **確かめられない。** 出荷したアーカイブに問題が見つかったとき、同じソースから作り直しても同じものになりません。どの入力から作られたのかを、比べて確かめられません
- **無駄な作り直しが起きる。** 作った結果のハッシュを使って処理を省く仕組みが、働かなくなります

## 考え方：結果に影響するものを、すべて入力にする

同じ入力から必ず同じ結果ができることを、**再現可能なビルド（reproducible build）**と呼びます。

違いが入り込む場所を1つずつ調べます。

| 違いの元 | 対策 |
|---|---|
| ディレクトリの列挙順 | パスの順に並べ替える |
| ファイルの更新時刻、作成者 | アーカイブに入れない |
| 作成した日時、パソコンの名前、入力の絶対パス | アーカイブに入れない |
| 構造体のすき間の値 | 第13章の規則で、すき間をなくした |
| `std::unordered_map`などを順にたどる処理 | 結果の並びに使わない |
| 複数のスレッドで処理した場合の、終わる順序 | 結果を集めてから、決まった順に書く |

並べ替えの規則にも注意が要ります。言語の設定に従う並べ替えは、環境で結果が変わります。`VPath`の比較は、バイト列としての比較です。だから`10`は`9`より前、`Banana`は`apple`より前になります。人間には不自然でも、どこでも同じです。

ツールの版が変われば、結果も変わってかまいません。版も入力の1つです。

## 実装

`code/ch17`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/pack.hpp`、`src/pack.cpp` | ファイルを集めて詰める |
| `tools/hako_pack.cpp`、`tools/CMakeLists.txt` | コマンド |
| `tests/pack_test.cpp`、`examples/pack_order.cpp` | テストと冒頭の実験 |

### 段階1：集めて詰める

`code/ch17/include/hako/pack.hpp`：

```cpp
#pragma once
// ファイルシステムの中身を、1個のアーカイブにまとめる。
#include "hako/archive_writer.hpp"
#include "hako/file_system.hpp"

namespace hako {

// 全ファイルのパス。並びは、どの環境でも同じパスの順
Result<std::vector<VPath>> collect_files(const FileSystem& fs);

struct PackReport {
    std::size_t files = 0;
    std::uint64_t input_bytes = 0;
    std::uint64_t archive_bytes = 0;
    Hash128 toc_hash; // 中身が同じアーカイブなら同じ値になる
};

// pathsの順に、sourceから読んで書く。1度にメモリに置くのは1ファイル
Result<PackReport> pack(FileSystem& source, std::span<const VPath> paths, BlockDevice& out);

} // namespace hako
```

入力は、ホストのディレクトリではなく`FileSystem`にしました。`HostDirFs`を渡せばディレクトリから、`MemoryFs`を渡せばメモリから、`ArchiveFs`を渡せば別のアーカイブから作れます。テストも書きやすくなります。

`code/ch17/src/pack.cpp`：

```cpp
#include "hako/pack.hpp"

#include <algorithm>
#include <string>

namespace hako {

namespace {

Status collect(const FileSystem& fs, const std::string& dir, std::vector<VPath>& files) {
    std::vector<std::string> directories;
    const auto visit = [&](const DirItem& item) {
        std::string path =
            dir.empty() ? std::string(item.name) : dir + '/' + std::string(item.name);
        if (item.is_directory) {
            directories.push_back(std::move(path));
        } else if (!item.is_deleted) {
            files.push_back(VPath::parse(path).value());
        }
    };
    HAKO_TRY(fs.list(VPath::parse(dir).value(), visit));
    for (const std::string& directory : directories) {
        HAKO_TRY(collect(fs, directory, files));
    }
    return {};
}

} // namespace

Result<std::vector<VPath>> collect_files(const FileSystem& fs) {
    std::vector<VPath> files;
    HAKO_TRY(collect(fs, "", files));
    std::ranges::sort(files); // listの順序は決まっていないので、ここで決める
    return files;
}

Result<PackReport> pack(FileSystem& source, std::span<const VPath> paths, BlockDevice& out) {
    ArchiveWriter writer(out);
    PackReport report;
    std::vector<std::byte> data;
    for (const VPath& path : paths) {
        const auto info = source.stat(path.id());
        HAKO_TRY(info);
        data.resize(static_cast<std::size_t>(info->size));
        const auto node = source.open(path.id());
        HAKO_TRY(node);
        const auto count = source.read(*node, 0, data);
        source.close(*node);
        HAKO_TRY(count);
        if (*count != data.size()) {
            return fail(Error::end_of_file); // 作成中にファイルが縮んだ
        }
        HAKO_TRY(writer.add(path, data));
        ++report.files;
        report.input_bytes += data.size();
    }
    HAKO_TRY(writer.finish());
    const auto header = read_header<ArchiveHeader>(out, 0, archive_magic, archive_version);
    HAKO_TRY(header);
    report.archive_bytes = out.size();
    report.toc_hash = header->toc_hash;
    return report;
}

} // namespace hako
```

`collect_files`が並べ替えを受け持ちます。`pack`は、渡された順序をそのまま使います。順序を決める部分を分けておくと、第20章で「読み込む順」に差し替えられます。

`data`は繰り返しの外にあります。いちばん大きいファイルの分だけ確保し、使い回します。

### 段階2：コマンドにする

`code/ch17/tools/hako_pack.cpp`：

```cpp
// ディレクトリの中身を、1個のアーカイブにまとめる。
#include "hako/host_dir_fs.hpp"
#include "hako/pack.hpp"
#include "hako/std_file_device.hpp"

#include <cstdio>
#include <format>
#include <string>
#include <system_error>

namespace {

int fail_with(std::string_view what, hako::Error error) {
    std::fputs(std::format("error: {}: {}\n", what, to_string(error)).c_str(), stderr);
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::puts("usage: hako-pack <directory> <archive>");
        return 2;
    }
    const std::filesystem::path input = argv[1];
    const std::filesystem::path output = argv[2];

    std::vector<hako::SkippedFile> skipped;
    const auto source = hako::HostDirFs::create(input, &skipped);
    if (!source) {
        return fail_with(argv[1], source.error());
    }
    for (const hako::SkippedFile& file : skipped) {
        std::fputs(std::format("error: {}: {}\n", file.path, file.reason).c_str(), stderr);
    }
    if (!skipped.empty()) {
        return 1; // 黙って抜かすと、ゲームの中で「見つからない」と言われるまで気づけない
    }

    // 別の名前で作り、できあがってから置き換える。失敗しても、前のアーカイブが残る
    std::filesystem::path temporary = output;
    temporary += ".tmp";
    {
        const auto out = hako::StdFileDevice::open(temporary, hako::OpenMode::create);
        if (!out) {
            return fail_with(argv[2], out.error());
        }
        const auto report = hako::collect_files(**source).and_then(
            [&](const auto& paths) { return hako::pack(**source, paths, **out); });
        if (!report) {
            return fail_with("cannot build the archive", report.error());
        }
        std::puts(std::format("{} files, {} bytes -> {} bytes, id {:016x}{:016x}", report->files,
                              report->input_bytes, report->archive_bytes, report->toc_hash.high,
                              report->toc_hash.low)
                      .c_str());
    }
    std::error_code ec;
    std::filesystem::rename(temporary, output, ec);
    if (ec) {
        return fail_with(argv[2], hako::Error::io);
    }
}
```

気をつけたことが2つあります。

1つ目は、使えない名前のファイルがあったら、全部表示してから失敗することです。警告だけで続けると、アーカイブからファイルが抜け、ゲームの中で初めて見つかります。

2つ目は、別の名前で作ってから、できあがったものを正式な名前に変えることです。途中で失敗しても、前のアーカイブはそのまま残ります。`std::filesystem::rename`は、同じ名前のファイルがあれば置き換えます。ただし、Windowsでは、置き換えられるファイルをゲームが開いたままだと失敗することがあります。ゲームの動作中に差し替える方法は、第30章で扱います。

試しに、ライブラリのヘッダーをまとめてみます。

```powershell
.\out\msvc\tools\Release\hako-pack.exe include include.hako
```

```text
27 files, 43782 bytes -> 45188 bytes, id 2c2faa2a51db6511e78a0217a66bb52b
```

Gitの設定で改行の文字が変わっていると、入力が違うので、サイズもIDも変わります。再現可能なのは「同じ入力なら」です。

## テスト

作る順序と更新時刻を変えた2つのディレクトリから、同じアーカイブができることを確かめます。

`code/ch17/tests/pack_test.cpp`（抜粋）：

```cpp
HAKO_TEST("pack: creation order and timestamps do not change the archive") {
    write_files("pack-one", false);
    write_files("pack-two", true);
    const std::vector<std::byte> one = pack_directory("pack-one");
    CHECK(one == pack_directory("pack-two"));
    CHECK(one == pack_directory("pack-one")); // もう一度作っても同じ
    fs::remove_all("pack-one");
    fs::remove_all("pack-two");
}
```

環境をまたいだ一致は、IDを書き込んでおくことで確かめます。3環境のどれで実行しても、同じ値でなければ失敗します。

`code/ch17/tests/pack_test.cpp`（抜粋）：

```cpp
HAKO_TEST("pack: the same input gives the same id on every platform") {
    hako::MemoryFs source;
    for (const std::string_view name : names) {
        CHECK(source.write_file(hako::VPath::parse(name).value(), std::as_bytes(std::span(name)))
                  .has_value());
    }
    const auto device = std::make_shared<hako::MemoryDevice>();
    const auto paths = hako::collect_files(source).value();
    CHECK_EQ(paths.front().view(), std::string_view("a-1"));
    const auto report = hako::pack(source, paths, *device).value();
    CHECK_EQ(report.files, 4u);
    CHECK_EQ(report.input_bytes, 16u);
    CHECK_EQ(report.archive_bytes, device->size());
    CHECK_EQ(report.toc_hash.low, 0x1d697232fda34be5u); // 形式を変えたら、この値も変わる

    const auto archive = hako::ArchiveFs::mount(device).value();
    CHECK(hako::collect_files(*archive).value() == paths);
}
```

形式を変えると、この値は変わります。うっかり形式を変えてしまったことにも気づけます。

```powershell
.\out\msvc\tests\Release\hako-tests.exe pack:
```

```text
[ ok ] pack: creation order and timestamps do not change the archive
[ ok ] pack: the same input gives the same id on every platform
[ ok ] pack: a missing file stops the build
3 run, 0 failed
```

コマンドそのものも、`ctest`から実行しています。`src`ディレクトリをまとめられることと、存在しないディレクトリを渡すと失敗することを確かめます。

## 設計を振り返る

**更新時刻を入れない代わりに、失うものがあります。** 「前回から変わったファイルだけを調べる」という処理に、時刻は便利です。ただし、それは作成ツールの内部の問題です。必要なら、アーカイブとは別のファイルに記録します。

**入力の一覧をファイルに書いて管理する方法もあります。** ディレクトリを丸ごと詰めると、作業中の一時ファイルまで入ることがあります。何を出荷するかを一覧で管理すれば防げます。その代わり、追加し忘れが起きます。規模の大きい開発では、一覧を自動で作り、差分を人が確かめる形が向きます。

残っている制約です。

- データの順序が、パスの順に固定されている（第20章）
- 作成のたびに全ファイルを読み直す。数十GBの規模では、変わったファイルだけを処理する仕組みが欲しくなります。本書では扱いません

## 演習

1. **確認**：アーカイブのヘッダーに、作成した日時を入れることにしました。どんな不都合が起きますか。日時を知りたいという要望には、ほかにどう応えられますか。
2. **改造**：`.psd`のような、出荷しない拡張子のファイルを除く機能を作ってください。`collect_files`の結果から取り除く関数として書き、テストしてください。
3. **設計**：100 GBの入力を、毎回全部読み直さずに作り直したいとします。何を記録しておけばよいですか。その記録が間違っていたとき、何が起きますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [reproducible-builds.org](https://reproducible-builds.org/docs/)
- [cppreference：std::filesystem::rename](https://en.cppreference.com/w/cpp/filesystem/rename)
