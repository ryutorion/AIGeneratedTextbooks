# 第25章　パッチの全体像

## この章で作るもの

ゲームを発売した後も、アーカイブは変わります。敵の強さを調整し、文章の誤りを直し、新しいマップを加えます。この部では、すでに配ったアーカイブを新しくする方法を作ります。

最初のこの章では、方式を選ぶための物差しを決め、比べるためのデータを用意します。3つの版のゲームデータと、版の違いを調べる関数`find_changes`を作ります。

## 問題：変わったのは5%なのに、全部を配り直す

最も簡単な更新は、新しいアーカイブを丸ごと配ることです。いまの道具だけで、すぐにできます。

この章で用意したデータでは、1,000個のファイルのうち、変わったのは約6%です。中身の量では約5%です。それでも、丸ごと配れば28 MB全部を受け取ることになります。100 GBのゲームなら、文章を1つ直すために100 GBです。

では、変わった部分だけを配れば解決かというと、そう簡単ではありません。受け取った後で新しいアーカイブを組み立てる時間、組み立てる間に必要な空き容量、更新した後の読み込みの速さも、遊ぶ人に影響します。

## 考え方：5つの物差し

パッチの方式は、次の5つで比べます。

| 物差し | 誰が困るか |
|---|---|
| 配布量 | 回線が遅い人。配信の費用を払う側 |
| 適用時間 | 遊び始めるまで待つ人 |
| 必要な空き容量 | ドライブに余裕がない人 |
| 書き込み量 | 適用時間に影響する。SSDの寿命にも関わる |
| 適用後の読み込み速度 | 更新した後、ずっと遊ぶ人 |

5つのすべてで最もよい方式はありません。例えば、配布量を限界まで減らすと、組み立てに時間がかかります。

### この部で作る方式

| 方式 | 考え方 | 章 |
|---|---|---|
| 丸ごと配る | 比較の基準 | 25 |
| 追加アーカイブ | 変わったファイルだけのアーカイブを重ねる | 26 |
| チャンク単位の更新 | 手元にあるチャンクを使い回し、ないものだけを受け取って組み立てる | 28 |
| バイナリ差分 | 変わったチャンクも、古い中身との違いだけを受け取る | 29 |

第27章では、差分の計算を工夫する前に、アーカイブの並べ方だけでパッチを小さくします。第30章で、途中で止まっても壊れない適用の手順を作ります。第31章で、版をいくつもまたぐ更新を扱います。

### ストアの差分配信

自分で作る前に、確かめておくことがあります。ゲームを配るストアの多くは、差分配信の機能を持っています。例えばSteamは、ファイルを約1 MBの区切りに分け、遊ぶ人が持っていない区切りだけを配ります。

ストアが差分を計算してくれるなら、自前の差分は要らないことが多くなります。両方を行うと、かえって損をすることもあります。自分で作った差分ファイルは、圧縮した新しいデータの塊です。ストアから見れば、毎回まったく新しいファイルなので、差分配信が効きません。

どちらに任せるかは、次のように考えます。

- **ストアに任せる**：配布先がそのストアだけで、ストアの差分で配布量が十分に小さい。このとき開発側がすべきなのは、差分が小さくなるアーカイブを作ること（第27章）
- **自分で作る**：自社サイトなど、差分配信のない経路でも配る。ゲームの実行中に追加データを受け取る。ストアが更新するファイルの単位では都合が悪い

本書は両方を扱います。ストアを使う場合も、第26章と第27章は役に立ちます。

## 実装

`code/ch25`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/changes.hpp`、`src/changes.cpp` | 2つの版の違いを調べる |
| `bench/game_versions.hpp` | 比較に使うゲームのデータ |
| `bench/versions.*` | 版ごとの違いを数える |
| `tests/changes_test.cpp` | テスト |

### 段階1：違いを調べる

`code/ch25/include/hako/changes.hpp`（抜粋）：

```cpp
// どれも、パスの順に並ぶ
struct Changes {
    std::vector<VPath> added;
    std::vector<VPath> changed;
    std::vector<VPath> removed;
};

// 中身を全部読んで比べる。名前を変えたファイルは、removedとaddedに1個ずつ現れる
Result<Changes> find_changes(FileSystem& from, FileSystem& to);
```

比べるのは`FileSystem`どうしです。アーカイブでも、ホストのディレクトリでも、同じ関数で比べられます。

`code/ch25/src/changes.cpp`（抜粋）：

```cpp
Result<Changes> find_changes(FileSystem& from, FileSystem& to) {
    const auto old_paths = collect_files(from);
    HAKO_TRY(old_paths);
    const auto new_paths = collect_files(to);
    HAKO_TRY(new_paths);

    Changes changes;
    std::ranges::set_difference(*new_paths, *old_paths, std::back_inserter(changes.added));
    std::ranges::set_difference(*old_paths, *new_paths, std::back_inserter(changes.removed));

    std::vector<VPath> both;
    std::ranges::set_intersection(*new_paths, *old_paths, std::back_inserter(both));
    std::vector<std::byte> buffer;
    Scratch scratch;
    for (const VPath& path : both) {
        const auto old_info = from.stat(path.id());
        HAKO_TRY(old_info);
        const auto new_info = to.stat(path.id());
        HAKO_TRY(new_info);
        bool same = old_info->size == new_info->size;
        if (same) { // 大きさが違えば、読むまでもない
            const auto old_hash = content_hash(from, path.id(), old_info->size, buffer, scratch);
            HAKO_TRY(old_hash);
            const auto new_hash = content_hash(to, path.id(), new_info->size, buffer, scratch);
            HAKO_TRY(new_hash);
            same = *old_hash == *new_hash;
        }
        if (!same) {
            changes.changed.push_back(path);
        }
    }
    return changes;
}
```

パスの一覧は並べ替えてあるので、標準ライブラリの集合の関数で、片方だけにあるものと、両方にあるものを分けられます。両方にあるものは、大きさを比べ、同じなら中身のハッシュを比べます。

中身を全部読むので、100 GBでは時間がかかります。パッチを作るのは開発側で、1回だけです。更新日時で済ませると速くなりますが、日時が変わっても中身が同じ場合や、その逆の場合を間違えます。

### 段階2：比べるためのデータ

最初の版は1,000個のファイルです。大きさは4 KiBから128 KiBで、第22章の3種類の中身（表、頂点データ、縮まないデータ）が3分の1ずつです。

版を1つ上げるたびに、次のように変えます。

| 変更 | 割合 | 実際の開発での例 |
|---|---:|---|
| 10か所の値を変える | 3% | 敵の強さの調整 |
| 途中に100バイトを挿し込む | 1% | 表に行を加える |
| 全部作り直す | 1% | 画像の差し替え |
| 消す | 0.5% | 使わなくなった素材 |
| 名前だけを変える | 0.5% | フォルダーの整理 |
| 新しく加える | 1% | 追加のマップ |

乱数の種を固定しているので、どの環境でも、何度作っても同じデータになります。

この割合は、筆者が決めたものです。**結果の数値は、この割合で変わります。** 自分のゲームで方式を選ぶときは、実際の過去の版どうしで測ってください。

## テスト

`code/ch25/tests/changes_test.cpp`（抜粋）：

```cpp
HAKO_TEST("changes: added, changed and removed files") {
    const auto bytes = [](std::string_view text) {
        const auto view = std::as_bytes(std::span(text));
        return std::vector<std::byte>(view.begin(), view.end());
    };
    const auto from = bench::to_memory_fs({{"a", bytes("same")},
                                           {"b", bytes("old")},
                                           {"c", bytes("short")},
                                           {"d/x", bytes("gone")},
                                           {"e", bytes("moved")}});
    const auto to = bench::to_memory_fs({{"a", bytes("same")},
                                         {"b", bytes("new")},
                                         {"c", bytes("longer")},
                                         {"d/y", bytes("")},
                                         {"f", bytes("moved")}});
    const auto changes = hako::find_changes(*from, *to).value();
    CHECK_EQ(names(changes.added), std::string("d/y f "));
    CHECK_EQ(names(changes.changed), std::string("b c "));
    CHECK_EQ(names(changes.removed), std::string("d/x e "));
    const auto none = hako::find_changes(*from, *from).value();
    CHECK(none.added.empty() && none.changed.empty() && none.removed.empty());
}
```

`e`を`f`に変えただけでも、`find_changes`からは「消えた」と「加わった」に見えます。名前の変更を特別に扱うことはしません。中身が同じなら、第20章の重複排除や、この後のチャンク単位の方式が、自然に無駄を省きます。

```powershell
.\out\msvc\tests\Release\hako-tests.exe changes:
```

```text
[ ok ] changes: added, changed and removed files
[ ok ] changes: the sample game has every kind of change
2 run, 0 failed
```

## データを数える

```powershell
.\out\msvc\bench\Release\hako-bench.exe versions
```

| 版 | ファイル数 | 中身の合計 | アーカイブ |
|---:|---:|---:|---:|
| 1 | 1,000 | 44,986,368 | 28,179,296 |
| 2 | 1,001 | 45,306,756 | 28,237,576 |
| 3 | 1,008 | 45,655,716 | 28,593,408 |

| 更新 | 加わった | 変わった | 消えた | 加わった、または変わったファイルの合計 | 新しいチャンクの合計 |
|---|---:|---:|---:|---:|---:|
| 1から2 | 13 | 50 | 12 | 2,470,788 | 1,337,172 |
| 2から3 | 14 | 45 | 7 | 2,736,928 | 1,906,260 |

「新しいチャンク」は、前の版のアーカイブのどこにもない、圧縮済みのチャンクです。1から2への更新では約1.3 MBで、アーカイブ全体の4.7%です。圧縮したチャンクを単位にして配るなら、これが下限の目安になります。

まだ性能は測っていません。同じデータを使い、次の章から方式を1つずつ加えていきます。WindowsとWSL2のUbuntuで、同じ数値になることを確かめました。

## 設計を振り返る

**合成したデータには限界があります。** 実際の開発では、変更はもっと偏ります。ある版では文章だけが変わり、別の版では画像が全部入れ替わります。本書のデータは、方式ごとの得意と不得意を見るための道具で、配布量を予測するものではありません。

**変更を記録しておく方法もあります。** 素材の管理ツールが、どのファイルを変えたかを知っているなら、全部を読んで比べる必要はありません。ただし、ツールの設定やビルドの手順が変わると、素材が同じでも出力が変わることがあります。最後に出力どうしを比べるほうが確実です。

残っている課題は、すべてこの後の章で扱います。

## 演習

1. **確認**：100 GBのゲームで、更新のたびに中身の5%が変わります。毎秒50 Mbit（約6 MB）の回線で、丸ごと配る場合と、変わった分だけを配る場合の時間を求めてください。
2. **改造**：`find_changes`の結果に、名前だけが変わったファイルの一覧`renamed`を加えてください。
3. **設計**：自分が遊んだゲームの更新を1つ思い出し、5つの物差しのどれを大切にしていたと思うか、理由とともに考えてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Steamworks Documentation：Uploading to Steam](https://partner.steamgames.com/doc/sdk/uploading)（約1 MBのチャンクによる差分と、アーカイブを作るときの注意）
