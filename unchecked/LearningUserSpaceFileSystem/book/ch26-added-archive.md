# 第26章　追加アーカイブ

## この章で作るもの

変わったファイルだけを入れた小さなアーカイブを作り、元のアーカイブの上に重ねます。元のアーカイブには触れません。

第10章で、層を重ねる仕組みは作りました。この章では、層をアーカイブで作れるようにし、何枚重ねても検索が遅くならない`PatchedFs`を加えます。

## 問題：重ねるほど遅くなる

第10章の`Vfs`は、上の層から順に「このファイルを持っていますか」と尋ねます。本体にしかないファイルを探すと、すべての層に尋ねることになります。

50,000個のファイルを持つ本体に、500個ずつの追加アーカイブを重ねて測りました。

| 重ねた数 | `Vfs`で、本体のファイルを探す |
|---:|---:|
| 0 | 22 ns |
| 1 | 44 ns |
| 3 | 88 ns |
| 7 | 180 ns |
| 15 | 350 ns |

ファイルの大半は本体にあるので、ほとんどの検索が最も遅い経路を通ります。更新を続けるほど、遅くなっていきます。

## 考え方

### 追加アーカイブの中身

追加アーカイブの形式は、普通のアーカイブと同じです。違うのは2か所だけで、どちらも第24章で場所を用意してあります。

- ヘッダーの`base_id`に、どのアーカイブの上に重ねるかを書く
- 消えたファイルの項目に、`flags`として1を書く。第10章の**削除の印（tombstone）**です

```mermaid
flowchart TB
    subgraph L2["v2の追加アーカイブ"]
        b2["b（新しい中身）"]
        c2["c（削除の印）"]
        d2["d（追加）"]
    end
    subgraph L1["v1の本体"]
        a1["a"]
        b1["b"]
        c1["c"]
    end
    subgraph R["見える結果"]
        ra["a"]
        rb["b"]
        rd["d"]
    end
    a1 --> ra
    b2 --> rb
    d2 --> rd
```

### 土台を間違えない

v2の追加アーカイブは、v1に重ねるために作ったものです。v3の本体に重ねると、古いファイルが新しいファイルを隠します。しかも、読み込みは成功してしまいます。

`base_id`には、1つ下の層の`toc_hash`を書きます。重ねるときに比べ、違っていれば断ります。

```text
v1の本体          toc_hash = A   base_id = 0
v2の追加アーカイブ  toc_hash = B   base_id = A
v3の追加アーカイブ  toc_hash = C   base_id = B
```

v2を飛ばしてv3を重ねることも、順番を入れ替えることもできません。

### 表を1つにまとめる

マウントのときに、すべての層の項目を1つの表に入れます。上の層から順に入れ、すでに同じパスがあれば入れません。残るのは、パスごとに最も上の層の項目だけです。

検索は、この表を1回引くだけになります。削除の印が見つかれば「ない」と答えます。下の層を見る必要はありません。

代わりに、マウントのたびに表を作る時間と、そのためのメモリが必要になります。

## 実装

`code/ch26`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_format.hpp` | `entry_removed` |
| `include/hako/archive_writer.hpp`、`src/archive_writer.cpp` | `base_id`と削除の印を書く |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | 削除の印を読む |
| `include/hako/patched_fs.hpp`、`src/patched_fs.cpp` | 重ねたアーカイブを1つに見せる |
| `include/hako/pack_patch.hpp`、`src/pack_patch.cpp` | 追加アーカイブを作る |
| `tools/hako_patch.cpp` | パッチを作るツール |
| `include/hako/error.hpp`、`src/error.cpp` | `wrong_base` |

### 段階1：削除の印

`ArchiveFs`は、印の付いた項目に`Error::deleted`を返します。

`code/ch26/src/archive_fs.cpp`（抜粋）：

```cpp
Result<const EntryRecord*> ArchiveFs::find_file(PathId path) const {
    const EntryRecord* entry = find(path);
    if (!entry) {
        return fail(Error::not_found);
    }
    if (entry->flags == entry_removed) {
        return fail(Error::deleted);
    }
    return entry;
}
```

これは第10章で決めた約束と同じなので、追加アーカイブを`Vfs`の層として使うこともできます。

### 段階2：追加アーカイブを作る

`code/ch26/src/pack_patch.cpp`（抜粋）：

```cpp
Result<PatchReport> pack_patch(FileSystem& from, const Hash128& from_id, FileSystem& to,
                               BlockDevice& out, ArchiveOptions options) {
    const auto changes = find_changes(from, to);
    HAKO_TRY(changes);
    std::vector<VPath> paths;
    std::ranges::merge(changes->added, changes->changed, std::back_inserter(paths));

    options.base_id = from_id;
    options.removed = changes->removed;
    auto archive = pack(to, paths, out, options);
    HAKO_TRY(archive);
    return PatchReport{.added = changes->added.size(),
                       .changed = changes->changed.size(),
                       .removed = changes->removed.size(),
                       .archive = *archive};
}
```

前章の`find_changes`が、必要なものをすべて教えてくれます。加わったものと変わったものを入れ、消えたものには印を付けます。

人が「消したファイルの一覧」を書く方法もありますが、書き忘れると、消したはずのファイルが残ります。2つの版を比べて作れば、忘れようがありません。

`a`というファイルを、`a`というディレクトリに変えた場合も、この方法なら正しく扱えます。`a`には削除の印が付き、`a/x`が加わります。

### 段階3：表をまとめる

`code/ch26/src/patched_fs.cpp`（抜粋）：

```cpp
Result<std::shared_ptr<PatchedFs>>
PatchedFs::mount(std::vector<std::shared_ptr<ArchiveFs>> layers) {
    if (layers.empty()) {
        return fail(Error::invalid_argument);
    }
    std::size_t total = 0;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const Hash128 expected = i == 0 ? Hash128{} : layers[i - 1]->header().toc_hash;
        if (layers[i]->header().base_id != expected) {
            return fail(Error::wrong_base);
        }
        total += layers[i]->entries_.size();
    }

    std::shared_ptr<PatchedFs> fs(new PatchedFs);
    fs->layers_ = std::move(layers);
    fs->refs_.reserve(total);
    fs->slots_.resize(std::bit_ceil(total * 2 + 1));
    const std::size_t mask = fs->slots_.size() - 1;
    for (std::size_t layer = fs->layers_.size(); layer-- > 0;) { // 上の層から入れる
        const ArchiveFs& archive = *fs->layers_[layer];
        for (std::size_t i = 0; i < archive.entries_.size(); ++i) {
            const std::uint64_t hash = archive.entries_[i].path_hash;
            std::size_t at = hash & mask;
            while (fs->slots_[at] != 0 && fs->refs_[fs->slots_[at] - 1].path_hash != hash) {
                at = (at + 1) & mask;
            }
            if (fs->slots_[at] == 0) {
                fs->refs_.push_back(
                    {hash, static_cast<std::uint32_t>(layer), static_cast<std::uint32_t>(i)});
                fs->slots_[at] = static_cast<std::uint32_t>(fs->refs_.size());
                continue;
            }
            // すでに上の層にある。違う名前なら、ハッシュが偶然一致している
            const Ref& upper = fs->refs_[fs->slots_[at] - 1];
            if (fs->layers_[upper.layer]->full_path(fs->entry_of(upper)) !=
                archive.full_path(archive.entries_[i])) {
                return fail(Error::already_exists);
            }
        }
    }
    return fs;
}
```

同じハッシュの項目が見つかったときだけ、名前も比べます。作成ツールは、1個のアーカイブの中での衝突を検査しますが、別々に作ったアーカイブの間の衝突は知りません。ここで比べるのは、層をまたいで重なった項目だけなので、わずかな回数で済みます。

`Ref`は、どの層の何番目の項目かを覚えます。

`code/ch26/include/hako/patched_fs.hpp`（抜粋）：

```cpp
    // あるパスについて、最も上の層にある項目
    struct Ref {
        std::uint64_t path_hash;
        std::uint32_t layer;
        std::uint32_t entry;
    };
```

`read`は、その層の`ArchiveFs`に任せます。圧縮や途中からの読み込みを、書き直す必要はありません。

### 段階4：一覧

一覧は、各層のディレクトリを集めて作ります。中のファイルが全部消えたディレクトリは見せません。そのために下の階層まで調べるので、一覧は遅くなります。ゲームの実行中に、毎フレーム呼ぶものではないと割り切りました。

`code/ch26/src/patched_fs.cpp`（抜粋）：

```cpp
Status PatchedFs::list(const VPath& dir, DirVisitor visit) const {
    std::map<std::string_view, DirItem> items;
    bool found = dir.view().empty();
    for (const auto& layer : layers_) {
        const DirRecord* record = layer->find_dir(dir.view());
        if (!record) {
            continue;
        }
        for (const EntryRecord& entry : layer->files_in(*record)) {
            if (const Ref* ref = find(PathId{entry.path_hash})) {
                items.insert_or_assign(layer->leaf(entry), DirItem{.name = layer->leaf(entry),
                                                                   .size = entry_of(*ref).size});
            }
        }
        for (const DirRecord& child : layer->dirs_in(*record)) {
            if (has_files(std::string(layer->full_path(child)))) {
                items.insert_or_assign(layer->leaf(child),
                                       DirItem{.name = layer->leaf(child), .is_directory = true});
            }
        }
    }
    if (!found && items.empty()) {
        return fail(Error::not_found);
    }
    for (const auto& [name, item] : items) {
        visit(item);
    }
    return {};
}
```

### 段階5：ツール

`hako-patch layer`は、新しい版と古い版のアーカイブから追加アーカイブを作ります。作った後で実際に重ね、新しい版と同じ中身になることまで確かめます。

```powershell
.\out\msvc\tools\Release\hako-patch.exe layer v2-patch.hako v2.hako v1.hako
.\out\msvc\tools\Release\hako-inspect.exe list v2-patch.hako
```

```text
1 added, 1 changed, 1 removed -> 432 bytes
version 1, content version 0, id bc075daab961185c16c098f183bceb44
3 files, 3 directories, 2 chunks of 65536 bytes, 432 bytes in total
      offset       stored         size  path
         128           10           10  maps/2.txt
         144           13           13  ui/title.txt
                             (removed)  maps/1.txt
```

## テスト

加える、変える、消す、復活させる、をまとめて確かめます。

`code/ch26/tests/patched_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("patched: files are added, replaced and removed") {
    const auto v1 = files({{"a", "1"}, {"b", "1"}, {"old/x", "1"}, {"old/y", "1"}, {"ui/t", "1"}});
    const auto v2 = files({{"a", "1"}, {"b", "22"}, {"new/z", "2"}, {"old/y", "1"}, {"ui/t", "1"}});
    const auto v3 = files({{"a", "1"}, {"b", "1"}, {"old/x", "3"}, {"ui/t", "1"}});
    auto layers = add_patch({archive(*v1)}, *v2);
    CHECK_EQ(layers[1]->header().entry_count, 3u); // b、new/z、old/xの削除の印
    const auto two = PatchedFs::mount(layers).value();
    CHECK(same_files(*two, *v2));
    CHECK_EQ(list(*two, ""), std::string("a b new/ old/ ui/ "));
    CHECK_EQ(two->stat("b"_vp)->size, 2u);
    CHECK(two->open("old/x"_vp).error() == Error::not_found);

    layers = add_patch(layers, *v3);
    const auto three = PatchedFs::mount(layers).value();
    CHECK(same_files(*three, *v3));                           // 消したファイルの復活も
    CHECK_EQ(list(*three, ""), std::string("a b old/ ui/ ")); // 空になったnewは見えない
    CHECK_EQ(list(*three, "new"), std::string("not found"));
}
```

`same_files`は、`find_changes`で違いがないことを確かめる関数です。重ねた結果が新しい版と同じなら、途中の作り方を細かく調べなくても、正しいと言えます。

前章のデータでも、5つの版を順に重ねて、毎回同じになることを確かめています。

土台を間違えた場合は、次のとおりです。

`code/ch26/tests/patched_fs_test.cpp`（抜粋）：

```cpp
HAKO_TEST("patched: a patch for another version is rejected") {
    const auto v1 = files({{"a", "1"}});
    const auto v2 = files({{"a", "2"}});
    const auto v3 = files({{"a", "3"}});
    const auto two = add_patch({archive(*v1)}, *v2);
    const auto three = add_patch(two, *v3);
    CHECK(PatchedFs::mount({three[0], three[2]}).error() == Error::wrong_base); // v2を飛ばした
    CHECK(PatchedFs::mount({three[0], three[2], three[1]}).error() == Error::wrong_base);
    CHECK(PatchedFs::mount({archive(*v2), three[1]}).error() == Error::wrong_base);
    CHECK(PatchedFs::mount({three[1]}).error() == Error::wrong_base); // 土台がない
    CHECK(PatchedFs::mount({}).error() == Error::invalid_argument);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe patched:
```

```text
[ ok ] patched: files are added, replaced and removed
[ ok ] patched: a file and a directory can trade places
[ ok ] patched: a patch for another version is rejected
[ ok ] patched: a patch also works as a layer of Vfs
[ ok ] patched: three versions of the sample game
5 run, 0 failed
```

## 効果を測る

検索の時間です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-lookup
```

| 重ねた数 | `Vfs`、ある | `Vfs`、ない | `PatchedFs`、ある | `PatchedFs`、ない | 表を作る時間 |
|---:|---:|---:|---:|---:|---:|
| 0 | 22 ns | 23 ns | 27 ns | 17 ns | 0.46 ms |
| 1 | 44 ns | 41 ns | 27 ns | 17 ns | 0.52 ms |
| 3 | 88 ns | 81 ns | 28 ns | 18 ns | 0.51 ms |
| 7 | 180 ns | 159 ns | 29 ns | 19 ns | 0.57 ms |
| 15 | 350 ns | 336 ns | 30 ns | 18 ns | 0.59 ms |

`PatchedFs`は、15枚重ねてもほとんど変わりません。その代わり、50,000個の項目の表を作るのに、起動のたびに約0.5ミリ秒かかります。

次は、前章のデータでv1からv2へ更新した結果です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-methods --rounds 9
```

| 方式 | 配布量 | 適用時間 | 空き容量 | 書き込み量 | 更新後に全部を読む | 跳び |
|---|---:|---:|---:|---:|---:|---:|
| 丸ごと | 28.24 MB | 69 ms | 28.24 MB | 28.24 MB | 21 ms | 1 |
| 追加アーカイブ | 1.39 MB | 8 ms | 1.39 MB | 1.39 MB | 21 ms | 108 |

適用時間は、受け取ったデータをファイルに書き、`flush`し、読み直して検査するまでの時間です。受信の時間は含みません。どちらの表も、この環境のWindowsでの中央値です。

配布量は約20分の1になりました。適用は、小さなファイルを1個置くだけです。

「跳び」は、1つ前の読み込みの続きではない位置を読んだ回数です。全部のファイルをパスの順に読むと、丸ごとなら最初の1回だけです。追加アーカイブでは、本体と行き来するので108回になりました。時間に差が出なかったのは、データがページキャッシュに載っているからです。ドライブから読むときは、跳びが多いほど不利になります。

参考として、WSL2のUbuntuでも、15枚重ねたときの検索は`Vfs`が182ナノ秒、`PatchedFs`が14ナノ秒でした。

## 設計を振り返る

**追加アーカイブは、適用がほとんど要らない方式です。** 失敗しても本体は無傷で、置いたファイルを消せば元に戻ります。空き容量もわずかです。頻繁に小さな更新を配るなら、有力な選択です。

**弱点は、使われないデータが残ることです。** 本体の古いファイルは、隠れているだけでドライブを占めています。更新を重ねるほど増え、読み込みの順序も崩れていきます。第31章で、積み重なった層をまとめ直します。

**1個の大きなファイルの一部だけが変わった場合は、全部を入れ直します。** 1 GBの音声ファイルの1か所を直すと、1 GBの追加アーカイブになります。第28章のチャンク単位の更新が得意とする場面です。

**`Vfs`の層と使い分けます。** `PatchedFs`は、作る順番が決まっている公式のパッチに向きます。modのように、利用者が付け外しするものは、`base_id`で縛れません。そちらは`Vfs`の層として重ねます。

## 演習

1. **確認**：v1に`a`、`b`があります。v2で`a`を消し、v3で同じ中身の`a`を戻しました。v2とv3の追加アーカイブには、それぞれ何が入りますか。
2. **改造**：重ねたアーカイブの中で、隠れて使われなくなったデータの合計を求める関数を作ってください。
3. **設計**：表を作る時間を、起動時ではなく更新時に移すことを考えてください。何をどこに保存し、どんなときに作り直しますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Linux Kernel Documentation：Overlay Filesystem](https://docs.kernel.org/filesystems/overlayfs.html)（層を重ねる仕組みと、消えたことを表す項目）
