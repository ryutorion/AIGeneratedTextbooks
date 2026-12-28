# 第31章　版をまたぐ更新

## この章で作るもの

これまでは、1つ前の版からの更新だけを考えてきました。実際には、半年ぶりに起動した人が、v1からv9へ更新することもあります。

- 1版ずつ当てる場合と、まとめて当てる場合の違いを測る
- 積み重なった追加アーカイブを、1個にまとめ直す
- 用意されたパッチの中から、配布量が最も少ない組み合わせを選ぶ

最後に、第5部で作った方式の選び方をまとめます。

## 問題：全部の組み合わせは用意できない

版が9つあると、「どの古い版から、どの新しい版へ」の組は36通りあります。v9へ更新するものだけでも8通りです。版が増えるたびに、全部の古い版からのパッチを作り直すことになります。

かといって、1つ前からのパッチだけを用意すると、v1の人は8個を順に当てることになります。途中の版でしか使わないデータまで受け取るかもしれません。

## 考え方

### 累積と逐次

```mermaid
flowchart LR
    v1 -->|逐次| v2 -->|逐次| v3 -->|逐次| v4
    v1 -->|累積| v4
```

- **逐次（incremental）**：1つ前の版からのパッチを、順に当てる
- **累積（cumulative）**：古い版から、一度に最新の版にする

同じファイルを毎回変えていると、逐次では途中の中身も受け取ります。累積なら最後の中身だけです。毎回違うファイルを変えているなら、合計はほぼ同じです。

### 測る

第25章の1,000個のファイルに、版を8回重ねました。毎回、無作為に選んだ約5%のファイルを変えます。v1から各版へ更新するときの配布量です。

```powershell
.\out\msvc\bench\Release\hako-bench.exe patch-chain --rounds 9
```

| 更新先 | 丸ごと | 追加、逐次 | 追加、累積 | 差分、逐次 | 差分、累積 | チャンク単位 |
|---|---:|---:|---:|---:|---:|---:|
| v2 | 28.24 | 1.39 | 1.39 | 0.43 | 0.43 | 1.45 |
| v3 | 28.59 | 3.33 | 3.32 | 1.21 | 1.19 | 3.34 |
| v4 | 28.76 | 4.55 | 4.32 | 1.54 | 1.53 | 4.31 |
| v5 | 28.55 | 6.29 | 5.93 | 1.96 | 1.93 | 5.71 |
| v6 | 28.84 | 8.82 | 7.73 | 2.91 | 2.88 | 7.40 |
| v7 | 29.19 | 10.63 | 8.95 | 3.64 | 3.64 | 8.54 |
| v8 | 29.51 | 12.46 | 10.55 | 4.22 | 4.20 | 10.05 |
| v9 | 29.61 | 14.59 | 11.59 | 4.77 | 4.78 | 11.00 |

単位はMBです。量を数えているだけなので、どの環境でも同じになります。

追加アーカイブでは、v9の時点で、逐次が累積より26%多くなりました。追加アーカイブは、ファイル全体を入れるからです。8回の更新のうちに2回以上変わったファイルが、その分だけ余計に配られます。

バイナリ差分では、ほとんど差がありません。変わった所だけを配るので、同じファイルの別の場所が変わっても、重なりが小さいためです。v9では、わずかに累積のほうが大きくなりました。

チャンク単位の更新には、逐次と累積の区別がありません。いつも、手元にない断片だけを受け取ります。

**変更のしかたによって、この結果は変わります。** 毎回同じ表を書き換えるゲームなら、累積がもっと有利です。自分のゲームの過去の版で測ってください。

### 積み重なった層をまとめる

追加アーカイブを逐次で8個重ねると、使われないデータが残ります。

重ねた状態を1つのファイルシステムとして読み、`pack`で新しいアーカイブに書き出せば、きれいな1個になります。`PatchedFs`も`FileSystem`なので、新しい処理はほとんど要りません。

第17章で、作成時刻やファイルの並び順に左右されないアーカイブを作るようにしました。そのおかげで、まとめ直した結果は、開発側が最新版を最初から作ったものと、1バイトも違いません。IDも同じになるので、次の更新は、丸ごとインストールした人とまったく同じように扱えます。

### 最も安い経路

用意されたパッチを、版と版を結ぶ道だと考えます。道の長さを配布量とすれば、「最も短い経路を探す問題」になります。

```mermaid
flowchart LR
    v1 -->|10| v2 -->|10| v3 -->|10| v4
    v1 -->|15| v3
    any["どの版からでも"] -->|"丸ごと100"| v4
```

v1からv4へは、1つずつ当てると30、v3へ飛ぶと25です。丸ごとの配布も、「どの版からでも使えるパッチ」として同じ図に入れられます。

この問題は、**ダイクストラ法（Dijkstra's algorithm）**で解けます。今の版から始め、まだ確定していない版のうち、最も安く来られるものを確定させる。これを、目的の版が確定するまで繰り返します。配布量は負にならないので、一度確定した版に、もっと安い来方が後から見つかることはありません。

## 実装

`code/ch31`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/update_path.hpp`、`src/update_path.cpp` | 経路を選ぶ |
| `tools/hako_patch.cpp` | `merge` |
| `tests/update_path_test.cpp`、`bench/patch_chain.*` | テストと測定 |

### 段階1：経路を選ぶ

`code/ch31/src/update_path.cpp`（抜粋）：

```cpp
Result<std::vector<std::size_t>> cheapest_updates(std::span<const PatchOffer> offers,
                                                  const Hash128& current, const Hash128& target) {
    struct Reached {
        std::uint64_t cost = 0;
        std::optional<std::size_t> last{}; // この版に来るために、最後に使うパッチ
        Hash128 previous{};
        bool settled = false;
    };
    std::map<Hash128, Reached> reached;
    reached[current] = {};
    while (true) {
        // まだ確定していない版のうち、最も安く来られるもの。これより安い来方は、もう現れない
        auto nearest = reached.end();
        for (auto it = reached.begin(); it != reached.end(); ++it) {
            if (!it->second.settled &&
                (nearest == reached.end() || it->second.cost < nearest->second.cost)) {
                nearest = it;
            }
        }
        if (nearest == reached.end()) {
            return fail(Error::not_found);
        }
        const Hash128 version = nearest->first;
        const std::uint64_t cost = nearest->second.cost;
        nearest->second.settled = true;
        if (version == target) {
            break;
        }
        for (std::size_t i = 0; i < offers.size(); ++i) {
            const PatchOffer& offer = offers[i];
            if (offer.from != version && offer.from != Hash128{}) {
                continue;
            }
            const auto [next, is_new] = reached.try_emplace(offer.to);
            if (is_new || cost + offer.download < next->second.cost) {
                next->second = {.cost = cost + offer.download, .last = i, .previous = version};
            }
        }
    }
    std::vector<std::size_t> path;
    for (Hash128 at = target; reached.at(at).last; at = reached.at(at).previous) {
        path.push_back(*reached.at(at).last);
    }
    std::ranges::reverse(path);
    return path;
}
```

版は多くても数百なので、最も安いものを毎回全部の中から探しています。数万を超えるなら、優先度付きの待ち行列を使います。

### 段階2：まとめ直すツール

```powershell
.\out\msvc\tools\Release\hako-patch.exe merge merged.hako v1.hako v2-patch.hako
```

中で行っているのは、`PatchedFs::mount`、`collect_files`、`pack`の3つだけです。

## テスト

まとめ直した結果が、最初から作ったアーカイブと同じになることを確かめます。

`code/ch31/tests/update_path_test.cpp`（抜粋）：

```cpp
HAKO_TEST("compaction: stacked archives become the same archive as a new install") {
    bench::GameFiles game = bench::make_first_version(80);
    std::vector<std::shared_ptr<hako::ArchiveFs>> layers;
    std::shared_ptr<hako::FileSystem> before = bench::to_memory_fs(game);
    const auto base = std::make_shared<hako::MemoryDevice>();
    CHECK(hako::pack(*before, hako::collect_files(*before).value(), *base).has_value());
    layers.push_back(hako::ArchiveFs::mount(base).value());
    for (std::uint64_t version = 2; version <= 5; ++version) {
        bench::make_next_version(game, version);
        const auto after = bench::to_memory_fs(game);
        const auto device = std::make_shared<hako::MemoryDevice>();
        CHECK(hako::pack_patch(*before, layers.back()->header().toc_hash, *after, *device)
                  .has_value());
        layers.push_back(hako::ArchiveFs::mount(device).value());
        before = after;
    }
    const auto stacked = hako::PatchedFs::mount(layers).value();
    hako::MemoryDevice merged;
    CHECK(hako::pack(*stacked, hako::collect_files(*stacked).value(), merged).has_value());

    hako::MemoryDevice fresh;
    CHECK(hako::pack(*before, hako::collect_files(*before).value(), fresh).has_value());
    CHECK(std::ranges::equal(merged.bytes(), fresh.bytes()));
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "update path"
.\out\msvc\tests\Release\hako-tests.exe compaction
```

```text
[ ok ] update path: the smallest total download wins
1 run, 0 failed
[ ok ] compaction: stacked archives become the same archive as a new install
1 run, 0 failed
```

## まとめ直す効果を測る

同じベンチマークが、v9の3つの形も比べています。

| 形 | ファイル数 | ディスク上の量 | 全部を読む時間 |
|---|---:|---:|---:|
| 追加アーカイブを8個重ねる | 9 | 42.8 MB | 22.4 ms（21.6〜23.7） |
| 累積の追加アーカイブを1個重ねる | 2 | 39.8 MB | 23.1 ms（22.0〜23.6） |
| まとめ直す | 1 | 29.6 MB | 22.2 ms（22.0〜22.5） |

この環境のWindowsでの中央値です。まとめ直しには、28 MBで約150ミリ秒かかりました。使わないデータが13 MB減り、本体の形は最初の状態に戻ります。

全部を読む時間は、3つとも変わりませんでした。ページキャッシュに載っているからです。ドライブから読むときの差は、この測定からは分かりません。

まとめ直しは、全部を展開し、圧縮し直します。100 GBのゲームで、更新のたびに行う処理ではありません。使われないデータの割合が、決めた値を超えたときだけ行います。

## 第5部のまとめ：どれを選ぶか

v1からv2への更新を、4つの方式で比べた結果です（第29章）。

| 方式 | 配布量 | 書き込み量 | 空き容量 | 適用後の配置 | どの版から使えるか |
|---|---|---|---|---|---|
| 丸ごと | 最大 | 全体 | 全体 | きれい | どれからでも |
| 追加アーカイブ | 小 | 変更分 | 変更分 | 崩れていく | 1つ前だけ |
| チャンク単位 | 小 | 全体 | 全体 | きれい | どれからでも |
| バイナリ差分 | 最小 | 全体 | 全体 | きれい | 決めた版だけ |

どの方式でも、アーカイブをいくつかに分けておけば、「全体」は変わったアーカイブだけの大きさになります。

選ぶときは、次の順に考えます。

1. **ストアの更新の仕組みを使うなら、自前のパッチは作らない。** ストアは、すでに差分を配っています。その上に自前の追加アーカイブやバイナリ差分を配ると、ストアから見れば新しいファイルが増えるだけです。二重に手間をかけて、使われないデータも残ります。第27章の配置だけを行い、アーカイブを直接更新してください
2. **小さな更新を頻繁に配り、すぐに遊べることが大事なら、** 追加アーカイブ。ときどきまとめ直す
3. **さまざまな版の人がいて、配布元を単純にしたいなら、** チャンク単位
4. **配布量が何より大事で、ほとんどの人が最新の1つ前にいるなら、** バイナリ差分。適用できない人のために、チャンク単位か丸ごとを併用する

本書の実装では、4つとも最後は同じアーカイブか、それと同じ中身のファイルシステムになります。途中で方式を変えても、ゲームのコードは変わりません。

## 設計を振り返る

**古い版の対応を、いつかやめます。** 5年前の版からの差分を用意し続けるより、丸ごとの配布に任せるほうが、作業も検査も減ります。`cheapest_updates`は、道がなければ丸ごとを選びます。

**配布量だけで選ぶと、適用が遅くなることがあります。** 道の長さを「配布量÷回線の速さ＋適用時間」にすれば、合計の時間が最も短い経路を選べます。同じ関数がそのまま使えます。

**飛ばした版のパッチも、検査が必要です。** 逐次なら8個、累積なら8通りを確かめます。本書のパッチは、適用後に必ずハッシュを確かめるので、間違った結果になることはありません。適用に失敗しないかどうかは、配布する前に確かめてください。

第5部では、更新が途中で止まっても壊れない手順を作りました。同じ考え方は、第7部のセーブデータで、もっと厳しい条件のもとで使います。

次の第6部では、アーカイブを、ゲームの画面を止めずに読みます。

## 演習

1. **確認**：パッチが、v1→v2（10）、v2→v4（30）、v1→v3（25）、v3→v4（12）の4個あります。v1からv4への最も安い経路と、その配布量は何ですか。
2. **改造**：使われないデータの割合が、指定した値を超えたときだけまとめ直すように、`merge`を変えてください。
3. **設計**：1つの版の中で、必ず受け取る本体と、日本語の音声のような選べる部品があります。この章の経路の選び方を、どう広げますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Steamworks Documentation：Uploading to Steam](https://partner.steamgames.com/doc/sdk/uploading)（ファイルの更新のしかたについての説明）
