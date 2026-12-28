# 第19章　ディレクトリの列挙

## この章で作るもの

パスを指定してファイルを開く処理は、項目の数によらず速くなりました。残っているのは、「このディレクトリに何があるか」を調べる処理です。

この章では、アーカイブの中にディレクトリの構造を記録し、必要な分だけを見て一覧を返せるようにします。

## 問題：100個を知るために、10万個を調べる

ゲームの実行中に、一覧が必要になることは多くありません。それでも、追加されたmodを調べる、音楽の一覧を画面に出す、開発用のメニューでマップを選ぶ、といった場面があります。

第16章の`list`は、全項目の名前を先頭から調べます。100個のファイルがあるディレクトリを1つ調べるのに、全体が10万ファイルのアーカイブでは約0.2ミリ秒かかりました。答えはいつも100個なのに、時間は全体の大きさに比例します。

第18章の枠の表は、ここでは役に立ちません。`maps/a`のハッシュを知っていても、「`maps/a/`で始まるもの」は探せないからです。

## 考え方：兄弟を隣に並べる

ディレクトリごとに、直下にあるものの番号を並べた表を作れば解決します。しかし、並べ方を工夫すると、番号の表はいりません。**同じ親を持つ項目を隣どうしに並べておけば、「何番目から何個」という2つの数で済みます。**

次の3個のファイルで考えます。

```text
a/b/y    a/z    top
```

ディレクトリは、根から近い順に番号を付けます。根が0番、その子が次、孫がその次です。この順序を**幅優先（breadth-first）**と呼びます。同じ親の子は、必ず続いた番号になります。

ファイルは、親ディレクトリの番号の順に並べます。

```mermaid
flowchart TB
    subgraph dirs["DirRecord"]
        d0["0番：根<br/>ディレクトリ 1番から1個<br/>ファイル 0番から1個"]
        d1["1番：a<br/>ディレクトリ 2番から1個<br/>ファイル 1番から1個"]
        d2["2番：a/b<br/>ディレクトリ なし<br/>ファイル 2番から1個"]
    end
    subgraph files["EntryRecord"]
        e0["0番：top"]
        e1["1番：a/z"]
        e2["2番：a/b/y"]
    end
    d0 --> d1 --> d2
    d0 -.-> e0
    d1 -.-> e1
    d2 -.-> e2
```

ファイルの検索は、枠の表がハッシュから番号を教えてくれるので、項目の並びには左右されません。だから、並び順を一覧のために使えます。

### DirRecord（24バイト）

| 位置 | 型 | 名前 | 意味 |
|---:|---|---|---|
| 0 | u32 | first_entry | 直下のファイルの、最初の番号 |
| 4 | u32 | entry_count | 直下のファイルの数 |
| 8 | u32 | first_dir | 直下のディレクトリの、最初の番号 |
| 12 | u32 | dir_count | 直下のディレクトリの数 |
| 16 | u32 | name_offset | パスの位置 |
| 20 | u16 | name_length | パスの長さ |
| 22 | u16 | leaf_offset | パスの中で、最後の名前が始まる位置 |

`EntryRecord`の`name_length`もu16に縮め、空いた2バイトに`leaf_offset`を入れます。一覧に返すのは、`a/b/y`ではなく`y`だからです。パスの長さは、第5章の規則で65,535バイトまでなので、u16に収まります。

ヘッダーの最後の予約領域は、`dir_count`になります。根は必ずあるので、1以上です。目次の並びは、`EntryRecord`、`DirRecord`、名前、枠の順です。

`archive-demo`の出力の、`DirRecord`の部分です。位置`0x8b`から24バイトずつ、2個あります。

```text
00000080  00 00 00 05 00 00 00 07 00 02 00 00 00 00 00 01  ................
00000090  00 00 00 01 00 00 00 01 00 00 00 0c 00 00 00 00  ................
000000a0  00 00 00 01 00 00 00 01 00 00 00 02 00 00 00 00  ................
000000b0  00 00 00 0c 00 00 00 01 00 00 00 61 2e 74 78 74  ...........a.txt
```

根は「ファイルは0番から1個、ディレクトリは1番から1個」、`d`は「ファイルは1番から1個、ディレクトリは0個」です。

## 実装

`code/ch19`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_format.hpp` | `DirRecord`、`leaf_offset`、`dir_count` |
| `src/archive_writer.cpp` | ディレクトリを集めて並べる |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | `list`を置き換え |
| `tests/archive_test.cpp`、`bench/list_cost.*` | テストと測定 |

### 段階1：ディレクトリを集めて並べる

`code/ch19/src/archive_writer.cpp`（抜粋）：

```cpp
struct Directories {
    std::vector<std::string_view> paths; // 幅優先
    std::map<std::string_view, std::uint32_t> index;
    std::vector<DirRecord> records;
};

// ファイルのパスから、途中のディレクトリをすべて集めて並べる
Directories make_directories(std::span<const VPath> files) {
    std::map<std::string_view, std::set<std::string_view>> children;
    for (const VPath& file : files) {
        for (std::string_view dir = parent_of(file.view()); !dir.empty(); dir = parent_of(dir)) {
            children[parent_of(dir)].insert(dir);
        }
    }
    Directories result;
    result.paths.push_back("");
    result.records.emplace_back();
    for (std::size_t i = 0; i < result.paths.size(); ++i) { // 後ろに足しながら進む
        const std::string_view dir = result.paths[i];
        result.index.emplace(dir, static_cast<std::uint32_t>(i));
        const auto& below = children[dir];
        result.records[i].first_dir = static_cast<std::uint32_t>(result.paths.size());
        result.records[i].dir_count = static_cast<std::uint32_t>(below.size());
        for (const std::string_view child : below) {
            result.paths.push_back(child);
            result.records.emplace_back();
        }
    }
    return result;
}

} // namespace
```

ファイルのパスから、途中のディレクトリをすべて取り出します。空のディレクトリは、アーカイブには現れません。

後半の繰り返しは、`paths`の後ろに子を足しながら、前から順に処理します。先に足したものが先に処理されるので、自然に幅優先になります。`std::set`の中は名前の順なので、兄弟も名前の順に並びます。

### 段階2：ファイルを親の順に並べる

`code/ch19/src/archive_writer.cpp`（抜粋）：

```cpp
    Directories dirs = make_directories(paths);
    const auto parent_index = [&](const Item& item) {
        return dirs.index.at(parent_of(item.path.view()));
    };
    std::ranges::stable_sort(items_, {}, parent_index); // 同じ親の中では、名前の順のまま
```

`items_`は、すでにパスの順に並んでいます。`std::ranges::stable_sort`は、比べた結果が同じものの順序を変えません。だから、親の番号だけで並べ替えれば、同じ親の中では名前の順が保たれます。

### 段階3：一覧を返す

まず、ディレクトリを探します。

`code/ch19/src/archive_fs.cpp`（抜粋）：

```cpp
// 根から1段ずつ、名前で二分探索する
const DirRecord* ArchiveFs::find_dir(std::string_view path) const {
    const DirRecord* dir = &dirs_[0];
    while (!path.empty()) {
        const std::size_t slash = path.find('/');
        const std::string_view name = path.substr(0, slash);
        const auto children = std::span(dirs_).subspan(dir->first_dir, dir->dir_count);
        const auto it = std::ranges::lower_bound(
            children, name, {}, [&](const DirRecord& child) { return leaf(child); });
        if (it == children.end() || leaf(*it) != name) {
            return nullptr;
        }
        dir = &*it;
        path = slash == path.npos ? std::string_view() : path.substr(slash + 1);
    }
    return dir;
}
```

`maps/a`なら、根の子から`maps`を探し、その子から`a`を探します。兄弟は名前の順に並んでいるので、二分探索が使えます。

一覧は、範囲を順に渡すだけです。

`code/ch19/src/archive_fs.cpp`（抜粋）：

```cpp
Status ArchiveFs::list(const VPath& dir, DirVisitor visit) const {
    const DirRecord* found = find_dir(dir.view());
    if (!found) {
        return fail(Error::not_found);
    }
    for (const DirRecord& child : std::span(dirs_).subspan(found->first_dir, found->dir_count)) {
        visit({.name = leaf(child), .is_directory = true});
    }
    for (const EntryRecord& entry :
         std::span(entries_).subspan(found->first_entry, found->entry_count)) {
        visit({.name = leaf(entry), .size = entry.size});
    }
    return {};
}
```

ディレクトリを先に、ファイルを後に返すようになりました。`FileSystem`の約束では、順序は決まっていません。`Vfs`を通せば、これまでどおり名前の順に並びます。

## テスト

`a`と`a.txt`、`a/b`と`a/b-`のように、似た名前が並ぶ場合を確かめます。区切りの`/`より前に来る文字が、名前に含まれる例です。

`code/ch19/tests/archive_test.cpp`（抜粋）：

```cpp
HAKO_TEST("archive: deep and wide directories") {
    const auto fs = ArchiveFs::mount(build({{"a/b/c/d", "1"},
                                            {"a/b-/x", "2"},
                                            {"a.txt", "3"},
                                            {"b/a", "4"},
                                            {"a/z", "5"},
                                            {"a/b/y", "6"}}))
                        .value();
    CHECK_EQ(list(*fs, ""), std::string("a/ b/ a.txt "));
    CHECK_EQ(list(*fs, "a"), std::string("b/ b-/ z "));
    CHECK_EQ(list(*fs, "a/b"), std::string("c/ y "));
    CHECK_EQ(list(*fs, "a/b/c"), std::string("d "));
    CHECK_EQ(list(*fs, "a/b/c/d"), std::string("not found")); // ファイルはディレクトリではない
    CHECK_EQ(list(*fs, "a/bb"), std::string("not found"));
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe archive:
```

```text
[ ok ] archive: files can be read back
[ ok ] archive: directories can be listed
[ ok ] archive: an empty archive is valid
[ ok ] archive: paths that cannot coexist are rejected
[ ok ] archive: the number of requests does not depend on the number of files
[ ok ] archive: damage is found where it is checked
[ ok ] archive: deep and wide directories
7 run, 0 failed
```

## 費用を測る

100個のファイルがあるディレクトリを1つ調べる時間を、全体のファイル数を変えて測りました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe list-cost
```

| 全体のファイル数 | 全部の名前を調べる | `ArchiveFs::list` | 参考：WSL2、全部 | 参考：WSL2、`list` |
|---:|---:|---:|---:|---:|
| 100 | 0.22 µs | 0.16 µs | 0.16 µs | 0.14 µs |
| 1,000 | 2.0 µs | 0.18 µs | 1.7 µs | 0.14 µs |
| 10,000 | 18.0 µs | 0.19 µs | 14.4 µs | 0.15 µs |
| 100,000 | 209 µs | 0.20 µs | 150 µs | 0.17 µs |

全体が1,000倍になっても、`list`の時間はほとんど変わりません。

目次に足した量は、ディレクトリ1個につき24バイトとパスの文字列です。1,000個のディレクトリがあっても、数十KiBに収まります。

## 設計を振り返る

**ディレクトリの情報を持たない設計もあります。** 実行時に一覧を使わないなら、この章の仕事はすべて不要です。必要な一覧は、作成時に「マップの一覧」のようなデータファイルとして書き出しておく方法もあります。何を表示するかを、制作者が選べる利点もあります。本書が持つことにしたのは、検査ツールや開発用のメニューで役立ち、費用がごくわずかだからです。

**ファイルとディレクトリを1種類の項目にまとめる設計もあります。** OSのファイルシステムの多くは、この形です。項目の種類が1つで済む代わりに、ファイルにもディレクトリにも使わないメンバーが残ります。検索の表も大きくなります。

残っている制約です。

- データの置き方は、まだ工夫していない（第20章）

## 演習

1. **確認**：`x/1`、`x/2`、`y/z/3`、`4`の4個のファイルを入れたアーカイブの、`DirRecord`を番号順に書き出してください。各ディレクトリの`first_dir`と`first_entry`も答えてください。
2. **改造**：ディレクトリの下にあるファイルを、子孫まで含めてすべて返す`list_all`を作ってください。この並び方で、子孫のファイルは続いた番号になりますか。
3. **設計**：幅優先ではなく、深さ優先（子孫をすべて並べてから、次の兄弟に進む順）にすると、何が得意になり、何が苦手になりますか。

解答例は[付録E](appendix-e.md)にあります。
