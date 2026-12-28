# 第27章　パッチが小さくなる配置

## この章で作るもの

差分の計算には、まだ手を付けません。その前に、アーカイブの作り方を変えるだけで、2つの版の違いを小さくします。

ストアの差分配信に任せる場合も、自分で差分を作る場合も、効果があります。`hako-pack`に、前の版のアーカイブを渡す機能を加えます。

## 問題：1%の変更で、100%が変わる

Steamは、ファイルを約1 MBの区切りに分け、手元にない区切りだけを配ります。第25章のデータで、同じことをしたらどうなるかを計算しました。アーカイブを1 MiBごとに切り、v1のどの区切りとも一致しないv2の区切りを合計します。

結果は、28.2 MBのうち28.2 MBでした。中身は5%しか変わっていないのに、**全部を配ることになります**。

理由は、位置がずれるからです。途中のファイルが100バイト大きくなると、それより後ろの全部が後ろにずれます。中身が同じでも、1 MiBごとに切った区切りの内容は、すべて別のものになります。

```text
v1  |AAAA|BBBB|CCCC|DDDD|
v2  |AAAx|ABBB|BCCC|CDDD|D      1文字増えただけで、後ろの区切りが全部変わる
```

## 考え方

### これまでの設計が役に立つ所

第4部で決めたことのいくつかは、パッチを小さくする効果も持っています。

- **チャンクごとに独立して圧縮する**：1か所の変更は、そのチャンクの中だけに影響する。全体を1続きに圧縮すると、変更した場所より後ろの圧縮結果が全部変わる
- **目次を1か所にまとめる**：位置がずれると、目次の数値は大量に変わる。それがデータの間に散らばっていると、全部の区切りが変わる
- **日時などを書かない**：同じ中身からは、同じバイト列ができる

それでも、データの位置のずれは残ります。

### 順序を保つ

まず、ファイルの並ぶ順を前の版と同じにします。順序が変わると、読み込みに合わせて並べた配置（第20章）も崩れます。変わっていないファイルは前と同じ順に並べ、新しいものは最後に置きます。

これだけでは、ずれはなくなりません。それでも、中身で一致を探す方式（次章）なら、続いたデータを1回でまとめて写せるようになります。

### 位置を保つ

ずれをなくすには、変わっていないデータの位置を動かさないことです。

前の版のデータを全部そのまま残し、変わったファイルだけを後ろに足します。目次は、一番後ろに新しく書きます。

```mermaid
flowchart LR
    subgraph v1["v1"]
        A1["A"] --- B1["B"] --- C1["C"] --- T1["目次"]
    end
    subgraph v2["v2"]
        A2["A"] --- B2["古いB<br/>（使わない）"] --- C2["C"] --- B3["新しいB"] --- D2["追加したD"] --- T2["目次"]
    end
    A1 -.->|同じ位置| A2
    C1 -.->|同じ位置| C2
```

先頭から古いデータの終わりまでは、ヘッダーを除いて1バイトも変わりません。

代償は2つあります。使われない古いデータが残って、アーカイブが少しずつ大きくなること。そして、変わったファイルが後ろに移り、読み込みの順序が崩れることです。

使われないデータを0で埋めない点に注意してください。古いBのあった場所を0にすると、その区切りが「変わった」ことになり、配る量が増えてしまいます。

## 実装

`code/ch27`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/pack.hpp`、`src/pack.cpp` | `keep_order`と`pack_after` |
| `include/hako/archive_writer.hpp`、`src/archive_writer.cpp` | 前のデータを残して書き足す |
| `tools/hako_pack.cpp` | 引数`--order`と`--after` |
| `bench/patch_layout.*` | 違いを数える |

### 段階1：順序を保つ

`code/ch27/src/pack.cpp`（抜粋）：

```cpp
std::vector<VPath> keep_order(const ArchiveFs& previous, std::span<const VPath> paths) {
    std::vector<std::pair<std::uint64_t, VPath>> known;
    std::vector<VPath> added;
    for (const VPath& path : paths) {
        if (const auto extent = previous.locate(path.id())) {
            known.emplace_back(extent->offset, path);
        } else {
            added.push_back(path);
        }
    }
    std::ranges::sort(known); // 位置の順。同じ位置なら、パスの順
    std::vector<VPath> result;
    for (auto& [offset, path] : known) {
        result.push_back(std::move(path));
    }
    result.insert(result.end(), added.begin(), added.end());
    return result;
}
```

前のアーカイブの目次に、位置が書いてあります。それで並べ替えれば、前の順序に戻ります。順序の一覧を別に保存しておく必要はありません。

### 段階2：前のデータを残す

`ArchiveWriter`に`continue_from`を加えます。最初の`add`より前に呼ぶと、前のアーカイブのデータをそのまま写します。

`code/ch27/src/archive_writer.cpp`（抜粋）：

```cpp
Status ArchiveWriter::continue_from(std::shared_ptr<BlockDevice> previous) {
    assert(position_ == 0);
    auto archive = ArchiveFs::mount(previous);
    HAKO_TRY(archive);
    if ((*archive)->header().chunk_size != options_.chunk_size ||
        (*archive)->header().asset_align != options_.asset_align) {
        return fail(Error::invalid_argument); // 前と同じ区切り方でなければ、比べられない
    }
    previous_ = std::move(*archive);
    previous_device_ = std::move(previous);
    const std::uint64_t end = previous_->header().toc_offset; // 目次の手前まで
    HAKO_TRY(out_.resize(0));
    std::vector<std::byte> buffer(1 << 20);
    while (position_ < end) {
        const auto part = std::span(buffer).first(
            static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), end - position_)));
        HAKO_TRY(previous_device_->read_at(position_, part));
        HAKO_TRY(append(part));
    }
    return write_object(out_, 0, ArchiveHeader{}); // 完成するまで開けないようにする
}
```

`add`は、データを圧縮した後で、前のアーカイブの同じパスの中身と比べます。

`code/ch27/src/archive_writer.cpp`（抜粋）：

```cpp
// 前のアーカイブの同じパスに、stored_と同じバイト列があるか
Result<bool> ArchiveWriter::is_same_as_previous(const VPath& path) {
    const auto extent = previous_ ? previous_->locate(path.id()) : fail(Error::not_found);
    if (!extent || extent->size != stored_.size()) {
        return false;
    }
    std::vector<std::byte> old(stored_.size());
    HAKO_TRY(previous_device_->read_at(extent->offset, old));
    return old == stored_;
}
```

バイト列が完全に同じなら、何も書かずに前の位置を指します。

圧縮した後で比べるので、圧縮のしかたも前と同じでなければなりません。チャンクの大きさや圧縮の処理を変えると、中身が同じでもバイト列が変わります。その場合は全部が新しいデータとして書かれ、正しく読めるものの、差分は大きくなります。**圧縮の改良は、出荷後のゲームでは慎重に行う必要があります。**

### 段階3：ツール

```powershell
.\out\msvc\tools\Release\hako-pack.exe assets v2.hako --after v1.hako
```

第20章では順序の一覧を3番目の引数で渡しましたが、`--order <ファイル>`と書くように変えました。

`--after`を付けると、できあがるアーカイブは、入力のファイルだけでなく、前のアーカイブにも左右されます。第17章の再現可能性は、「同じ入力と、同じ前のアーカイブからは、同じ結果になる」という形に変わります。出荷したアーカイブは、必ず保存しておいてください。

## テスト

変わっていないファイルが1つも動いていないことを、版を3回上げながら確かめます。

`code/ch27/tests/pack_test.cpp`（抜粋）：

```cpp
HAKO_TEST("pack: unchanged data stays where it was") {
    bench::GameFiles game = bench::make_first_version(100);
    Packed one;
    auto files = bench::to_memory_fs(game);
    CHECK(hako::pack(*files, hako::collect_files(*files).value(), *one.device).has_value());
    one.fs = hako::ArchiveFs::mount(one.device).value();
    for (std::uint64_t version = 2; version <= 4; ++version) {
        bench::make_next_version(game, version);
        files = bench::to_memory_fs(game);
        Packed two;
        const auto paths = hako::collect_files(*files).value();
        CHECK(hako::pack_after(one.device, *files, paths, *two.device).has_value());
        two.fs = hako::ArchiveFs::mount(two.device).value();
        CHECK(same_files(*two.fs, *files));

        const auto changes = hako::find_changes(*one.fs, *two.fs).value();
        std::size_t moved = 0;
        for (const VPath& path : paths) {
            const auto before = one.fs->locate(path.id());
            moved += before && before->offset != two.fs->locate(path.id())->offset;
        }
        CHECK_EQ(moved, changes.changed.size()); // 動いたのは、変わったファイルだけ
        one = two;
    }
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe pack:
```

```text
[ ok ] pack: creation order and timestamps do not change the archive
[ ok ] pack: the same input gives the same id on every platform
[ ok ] pack: a missing file stops the build
[ ok ] pack: load order, alignment and duplicates
[ ok ] pack: the order of the previous archive can be kept
[ ok ] pack: unchanged data stays where it was
6 run, 0 failed
```

## 違いを数える

第25章のv1を、使う順の代わりに無作為な順で並べ、v2の並べ方を3通りに変えました。時間ではなく量を数えているので、どの環境でも同じ数値になります。

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-layout
```

| v2の並べ方 | アーカイブ | 新しいチャンク | 新しい1 MiBの区切り | 順に読むときの跳び |
|---|---:|---:|---:|---:|
| 順序を変える | 28,237,576 | 1,337,172 | 28,237,576 | 1,001 |
| 順序を保つ | 28,237,576 | 1,337,172 | 28,237,576 | 0 |
| 位置を保つ | 29,560,056 | 1,337,172 | 3,345,656 | 99 |

位置を保つと、1 MiBの区切りで数えた違いは、28.2 MBから3.3 MBに減りました。アーカイブは4.7%大きくなり、順に読むときの跳びが99回増えました。

圧縮済みのチャンクを単位にして中身で比べると、並べ方によらず約1.3 MBです。中身で比べる方式は、位置のずれに影響されません。次章で作るのは、この方式です。

跳びは、v1の順序を基準に数えました。「順序を変える」は、読む順序のほうを変えなかった場合なので、最も悪い例です。

### チャンクの大きさ

| チャンク | アーカイブ | 新しいチャンク |
|---:|---:|---:|
| 4 KiB | 29,381,336 | 923,276 |
| 16 KiB | 28,547,736 | 1,249,072 |
| 64 KiB | 28,237,576 | 1,337,172 |
| 256 KiB | 28,186,552 | 1,333,764 |

小さくすると、1か所の変更で入れ替わる量が減ります。64 KiBと256 KiBがほぼ同じなのは、このデータのファイルが最大128 KiBで、その多くが64 KiB以下だからです。大きなファイルの一部だけを変えるゲームなら、差はもっと開きます。

## 設計を振り返る

**どちらを選ぶかは、配り方で決まります。** 固定の区切りで差分を取るストアを使うなら、位置を保つ方法が大きく効きます。中身で比べる自前の方式なら、順序を保つだけで足ります。その場合は、使われないデータを抱える必要がありません。

**いつか、作り直します。** 位置を保ち続けると、使われないデータが増えていきます。例えば、使われないデータが全体の2割を超えたら、`--after`を付けずに作り直します。その更新だけは、差分が大きくなります。大型の追加データと同じ時期に合わせると、目立ちません。

**アーカイブを分ける方法もあります。** マップごと、言語ごとに分ければ、変更の影響はその1個に限られます。実際の製品でも広く使われています。分けすぎると、第3章で見た「ファイルを開く費用」が戻ってくるので、数十から数百MB程度が目安になります。

**空いた場所を再利用する方法もあります。** 新しいBが古いBより小さければ、同じ場所に書けます。アーカイブが大きくなりにくくなる代わりに、変わった区切りがあちこちに散らばります。このデータのように変更が全体に散らばっていると、ほとんどの区切りに変更が入り、固定の区切りの差分は小さくなりません。

## 演習

1. **確認**：10 GBのアーカイブの先頭近くで、1個のファイルが100バイト大きくなりました。順序を保って作り直すと、1 MiBの区切りで何GBが変わりますか。位置を保つと、どうなりますか。
2. **改造**：アーカイブの中で、どこからも指されていないデータの割合を求める関数を作り、`hako-pack --after`の最後に表示してください。
3. **設計**：言語ごとの音声が、全体の4割を占めるゲームがあります。アーカイブをどう分けますか。分け方は、パッチと、インストール時の容量にどう影響しますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Steamworks Documentation：Uploading to Steam](https://partner.steamgames.com/doc/sdk/uploading)（パックファイルの作り方と更新の量についての注意）
