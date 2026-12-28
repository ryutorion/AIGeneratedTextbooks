# 第20章　データの配置

## この章で作るもの

目次は十分に速くなりました。この章では、アーカイブの大部分を占めるデータの置き方を工夫します。

加えるのは3つです。使う順に並べること、区切りのよい位置から始めること、同じ中身を1回しか書かないことです。

## 問題：一緒に使うファイルが、離れて置かれている

ステージ3を始めるとき、500個のファイルを読むとします。アーカイブには全部で5,000個あり、パスの順に並んでいます。ステージ3で使う500個は、あちこちに散らばっています。

第3章で、隣り合うファイルを1回の要求でまとめて読むと速くなることを確かめました。しかし、散らばっていると、まとめられません。5,000個の中に無作為に散らばった500個を読む場合、位置の順に並べ直して、すき間が4 KiB以内のものをまとめても、500回の要求が429回にしか減りませんでした（後の測定です）。

## 考え方1：使う順に並べる

データの順序は、作成ツールが自由に決められます。目次が位置を覚えているので、どう並べても読む側のコードは変わりません。

```mermaid
flowchart TB
    subgraph A["パスの順"]
        a1["敵"] --- a2["ステージ3"] --- a3["音"] --- a4["ステージ3"] --- a5["UI"] --- a6["ステージ3"]
    end
    subgraph B["使う順"]
        b1["ステージ3"] --- b2["ステージ3"] --- b3["ステージ3"] --- b4["敵"] --- b5["音"] --- b6["UI"]
    end
    A -->|"3回の要求"| ra["ステージ3"]
    B -->|"1回の要求"| rb["ステージ3"]
```

使う順は、ゲームを実際に動かし、開いたファイルを順に記録すれば分かります。本書のツールは、その記録をテキストファイルで受け取ります。

1個のファイルを、複数のステージで使うこともあります。その場合は、最初に使うステージの場所に置くか、共通のファイルとして別にまとめます。ステージごとに複製する方法もあります。昔のゲームが、光学ディスクの読み取り位置の移動を減らすために使った方法です。容量と引き換えなので、今のSSDでは、効果を測ってから選んでください。

順序は、一度決めたらむやみに変えません。並びが変わると、パッチが大きくなるからです。第27章で詳しく扱います。

## 考え方2：始まりの位置をそろえる

各ファイルのデータを、決まった数の倍数の位置から始めることを、**アラインメント（alignment、整列）**と呼びます。

そろえる理由は、用途によって違います。

| 区切り | 役に立つ場面 |
|---:|---|
| 16 | 読み込んだデータをSIMD命令で処理する。目で見て分かりやすい |
| 4,096 | OSのキャッシュを通さずに読む機能は、位置をドライブの区切りに合わせるよう求める。固定の区切りで差分を取る配信機構とも相性がよい |
| 65,536 | GPU用の大きなデータを、直接読み込む機構の一部が求める |

そろえると、前のデータとの間にすき間ができます。どれだけ増えるかを測りました。1 KiBから33 KiBのファイル5,000個、合計約56 MBのデータです。

| 区切り | アーカイブのサイズ | 増えた割合 |
|---:|---:|---:|
| 1（そろえない） | 56,295,372 | — |
| 16 | 56,333,176 | 0.07% |
| 512 | 57,567,672 | 2.3% |
| 4,096 | 71,625,144 | 27% |
| 65,536 | 328,051,128 | 483% |

4,096では、1ファイル当たり平均2 KiBほどのすき間ができます。小さなファイルが多いほど、割合が大きくなります。

標準C++の読み込みでは、そろえても速くなる理由が見当たりません。本書の既定値は16にし、作るときに変えられるようにします。

## 考え方3：同じ中身を1回だけ書く

ゲームのデータには、同じ内容のファイルがよく混ざっています。別の場所にコピーされた画像や、空のテンプレートなどです。

中身の128ビットハッシュを覚えておき、同じものが来たら、データを書かずに前の位置を指します。これを**重複排除（deduplication）**と呼びます。目次の2つの項目が同じ位置を指しても、読むだけなら問題は起きません。

第14章で見たとおり、128ビットのハッシュの一致は、中身の一致と見なします。バイト列を比べ直すことはしません。

## 実装

`code/ch20`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/archive_writer.hpp`、`src/archive_writer.cpp` | 整列と重複排除 |
| `include/hako/pack.hpp`、`src/pack.cpp` | 順序の指定 |
| `include/hako/archive_fs.hpp`、`src/archive_fs.cpp` | データの範囲を返す`locate` |
| `tools/hako_pack.cpp` | 読み込み順のファイルを受け取る |
| `tests/pack_test.cpp`、`bench/layout.*` | テストと測定 |

形式は変わりません。同じ形式の中で、値の決め方だけを変えます。

### 段階1：整列と重複排除

`code/ch20/src/archive_writer.cpp`（抜粋）：

```cpp
Status ArchiveWriter::add(const VPath& path, ByteSpan data) {
    assert(std::has_single_bit(options_.asset_align));
    if (path.view().empty()) {
        return fail(Error::invalid_argument);
    }
    if (position_ == 0) {
        HAKO_TRY(out_.resize(0));
        HAKO_TRY(append(bytes_of(ArchiveHeader{}))); // 場所だけ空けておく
    }
    if (data.empty()) {
        items_.push_back({path, 0, 0}); // 読まれないので、位置に意味はない
        return {};
    }
    const Hash128 hash = hash128(data);
    if (const auto same = known_.find(hash); same != known_.end()) {
        items_.push_back({path, same->second, data.size()});
        duplicate_bytes_ += data.size();
        return {};
    }
    HAKO_TRY(align());
    known_.emplace(hash, position_);
    items_.push_back({path, position_, data.size()});
    return append(data);
}
```

`code/ch20/src/archive_writer.cpp`（抜粋）：

```cpp
Status ArchiveWriter::align() {
    const std::uint64_t over = position_ % options_.asset_align;
    const std::vector<std::byte> zeros(
        static_cast<std::size_t>(over == 0 ? 0 : options_.asset_align - over));
    return append(zeros);
}
```

すき間には0を書きます。再現可能なビルドのためにも、値を決めておく必要があります。

空のファイルは、位置を0にします。データがないので、そろえるためのすき間も要りません。

### 段階2：順序を指定する

`code/ch20/src/pack.cpp`（抜粋）：

```cpp
Result<std::vector<VPath>> put_first(std::span<const VPath> paths, std::span<const VPath> first) {
    std::set<VPath> rest(paths.begin(), paths.end());
    std::vector<VPath> result;
    for (const VPath& path : first) {
        if (rest.erase(path) == 0) {
            return fail(Error::not_found); // 一覧にないか、2回書かれている
        }
        result.push_back(path);
    }
    for (const VPath& path : paths) {
        if (rest.contains(path)) {
            result.push_back(path);
        }
    }
    return result;
}
```

一覧にあるものを先に置き、残りはパスの順で続けます。一覧に存在しないファイルがあれば失敗にします。名前を変えたのに一覧を直し忘れたことに、気づけるようにするためです。

`hako-pack`の3番目の引数で、一覧のファイルを渡せます。

```powershell
.\out\msvc\tools\Release\hako-pack.exe assets game.hako load-order.txt
```

### 段階3：場所を教える

`code/ch20/src/archive_fs.cpp`（抜粋）：

```cpp
Result<ArchiveFs::Extent> ArchiveFs::locate(PathId path) const {
    const EntryRecord* entry = find(path);
    if (!entry) {
        return fail(Error::not_found);
    }
    return Extent{entry->offset, entry->size};
}
```

読み込みをまとめるには、どのファイルがどこにあるかを知る必要があります。ここでは測定で使います。ゲームの読み込みに組み込むのは第36章です。

## テスト

`code/ch20/tests/pack_test.cpp`（抜粋）：

```cpp
HAKO_TEST("pack: load order, alignment and duplicates") {
    hako::MemoryFs source;
    const auto add = [&](std::string_view name, std::string_view text) {
        CHECK(source.write_file(hako::VPath::parse(name).value(), std::as_bytes(std::span(text)))
                  .has_value());
    };
    add("a", "first");
    add("b", "second");
    add("c", "first"); // aと同じ中身
    add("d", "");
    const hako::VPath b = hako::VPath::parse("b").value();
    const auto paths = hako::collect_files(source).value();
    const auto ordered = hako::put_first(paths, std::span(&b, 1)).value();
    CHECK_EQ(ordered[0].view(), std::string_view("b"));
    CHECK_EQ(ordered[1].view(), std::string_view("a"));
    CHECK_EQ(ordered.size(), 4u);
    const hako::VPath twice[] = {b, b};
    CHECK(hako::put_first(paths, twice).error() == hako::Error::not_found);

    const auto device = std::make_shared<hako::MemoryDevice>();
    const auto report = hako::pack(source, ordered, *device, {.asset_align = 256}).value();
    CHECK_EQ(report.duplicate_bytes, 5u);
    const auto archive = hako::ArchiveFs::mount(device).value();
    const auto offset = [&](std::string_view name) {
        return archive->locate(hako::path_id(name)).value().offset;
    };
    CHECK_EQ(offset("b"), 256u);
    CHECK_EQ(offset("a"), 512u);
    CHECK_EQ(offset("c"), 512u);
    CHECK_EQ(archive->stat(hako::path_id("d"))->size, 0u);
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
4 run, 0 failed
```

## 効果を測る

5,000個の中から500個（合計4.9 MiB）を、決まった順に読みます。

```powershell
.\out\msvc\bench\Release\hako-bench.exe layout --rounds 15
```

| 置き方 | 読み方 | 要求の回数 | Windows | 参考：WSL2 |
|---|---|---:|---:|---:|
| パスの順 | 1個ずつ | 500 | 4.71 ms | 0.51 ms |
| パスの順 | 並べ直して、まとめる | 429 | 4.06 ms | 0.40 ms |
| 使う順 | 1個ずつ | 500 | 2.56 ms | 0.39 ms |
| 使う順 | まとめる | 5 | 2.37 ms | 0.25 ms |

この環境での、15周の中央値です。`StdFileDevice`で読み、ページキャッシュに載った状態です。

使う順に並べてまとめると、要求は500回から5回に減り、時間は約半分になりました。

Windowsでは、まとめなくても、並べただけで速くなっています。`std::fstream`は少し先まで読んでおくので、続きを読むときに待たずに済むからだと考えられます。

**この測定は、配置の効果を控えめに示しています。** データがすでにメモリにあるので、ドライブの動作は含まれていません。ドライブから読む場合は、要求の回数の影響がもっと大きくなるはずですが、本書ではコールドの状態を確実に作れていないので、数値は載せません。環境が変わっても確かなのは、要求が100分の1になったことです。

## 設計を振り返る

**区切りを大きくする設計が勝つ条件**は、読み込みの仕組みがそれを求める場合です。OSのキャッシュを通さない読み込みや、GPUへ直接送る機構を使うなら、4,096や65,536が必要になります。小さなファイルをたくさん持つゲームでは、すき間が増えすぎないように、小さなファイルどうしをまとめてから区切りにそろえる方法もあります。

**自動で並べ替える方法もあります。** 複数の場面の記録から、要求の合計が最も少なくなる順序を探す方法です。場面が多く、共有するファイルも多いと、手で決めるのは難しくなります。ただし、計算のたびに結果が変わると、パッチが膨らみます。前回の順序を出発点にして、変更を小さくする工夫が必要です。

残っている制約です。

- ファイルの大きさはそのままで、配布量は減っていない（第21〜23章）
- 要求をまとめる処理は、まだゲームの読み込みに組み込まれていない（第36章）

## 演習

1. **確認**：区切りが512で、書き終えた位置が1,300のとき、次のデータはどこから始まりますか。すき間は何バイトですか。
2. **改造**：`Vfs`で開いたファイルを順に記録し、`load-order.txt`として書き出す仕組みを作ってください。別の`FileSystem`を包み、`open`のたびに記録する形にするとよいでしょう。
3. **設計**：ステージ1とステージ2の両方で使うファイルが200個あります。共通の場所にまとめる方法と、両方のステージに複製する方法を比べてください。ドライブの種類や、アーカイブの容量の制限によって、答えは変わりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Microsoft Learn：File Buffering](https://learn.microsoft.com/en-us/windows/win32/fileio/file-buffering)（キャッシュを通さない読み込みで、位置と長さに求められる条件）
