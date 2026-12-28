# 第3章　ゲームが独自のファイルシステムを持つ理由

## この章で作るもの

第1章で、2個のファイルを1個のイメージに詰めました。詰めると、本当に速くなるのでしょうか。

「ファイルを1個にまとめれば速い」とはよく言われますが、理由まで確かめる機会は多くありません。この章では、ベンチマークプログラム`hako-bench`を作って測ります。以降の章でも項目を足しながら使い続ける道具です。

章の終わりには、自分のゲームのアセットについて、まとめることで得をするのか、しないのかを、数字で判断できるようになります。

## 問題：小さなファイルが1,000個

まず、結果の一部を先に見せます。16 KiBのファイルを1,000個、1個ずつ開いて読んで閉じる処理は、筆者のWindows機で約28ミリ秒かかりました。データはすべてOSのメモリに載っていて、SSDからの読み出しは起きていない状態です。

60 fpsのゲームでは、1フレームは約16.7ミリ秒です。合計16 MB弱を、しかもメモリからコピーするだけで、2フレーム近くを使ったことになります。

時間はどこに消えたのでしょうか。

## 考え方：1回の操作を分解する

ファイルを1個読む処理は、3つに分かれます。

```mermaid
flowchart LR
    A["開く<br/>名前をたどり、権限を調べ、<br/>管理用の情報を作る"] --> B["読む<br/>データをコピーする"] --> C["閉じる<br/>管理用の情報を片づける"]
```

「読む」の時間は、おおよそデータの量に比例します。「開く」と「閉じる」の時間は、データが1バイトでも1 GBでも、あまり変わらないはずです。そうだとすれば、小さなファイルほど「開く」と「閉じる」の割合が大きくなります。

この予想を確かめるために、5つの方式を比べます。どれも同じ内容を、同じ順に読みます。

| 方式 | 手順 | 何が分かるか |
|---|---|---|
| A | ばらファイルを1個ずつ、開く → 読む → 閉じる | 基準 |
| B | ばらファイルを先にまとめて開いておき、読むだけ | 開閉と読み込みを切り離す |
| C | 1個のアーカイブを、アセットごとに開く → 移動 → 読む → 閉じる | **まとめるだけ**で速くなるのか |
| D | アーカイブを開いたまま、移動して読む | ハンドルを使い回す効果 |
| E | Dと同じだが、隣り合う範囲を最大1 MiBまでまとめて読む | 要求の回数を減らす効果 |

**アーカイブ（archive）**は、複数のファイルを1個にまとめたものです。ここでは、中身をすき間なくつないだだけの単純なファイルを使います。ファイルの大きさがすべて同じなので、i番目の位置は「大きさ × i」で求まり、目次はいりません。

大事なのはCです。もしCがDと同じくらい速ければ、効果の理由は「1個にまとめたこと」です。CがAと同じくらい遅ければ、理由は「開閉をやめたこと」になります。

### 測定を台無しにするもの

速さの測定は、間違えても数字だけは出てしまいます。次の点に手を打ちます。

| 落とし穴 | 対策 |
|---|---|
| 読んだデータを使わないと、最適化で処理ごと消えることがある | 読んだ内容からチェック値を計算し、正解と比べる |
| チェック値の計算時間が混ざる | 全部読み終えてから、測定の外で計算する |
| 先に測った方式が、後の方式のためにデータをメモリに載せてしまう | 最初の1周は記録せず、方式の順番を毎回入れ替える |
| 時計を読むこと自体に時間がかかる | 合計だけの測定と、内訳の測定を別々に行う |
| 1回だけの値は、偶然に左右される | 9回測り、中央値と最小・最大を示す |

OSは一度読んだファイルの内容を、空いているメモリに残しておきます。これを**ページキャッシュ（page cache）**と呼びます。載っている状態を**ウォーム（warm）**、載っていない状態を**コールド（cold）**と呼び、結果はまったく違うものになります。本章で測るのはウォームです。コールドについては後で触れます。

## 実装

`code/ch03`は、前章の完成状態に`bench/`を加えたものです。変更は`CMakeLists.txt`の1行と、`bench/`の追加だけです。

`code/ch03/CMakeLists.txt`（抜粋）：

```cmake
enable_testing()
add_subdirectory(tests)
add_subdirectory(bench)
```

`code/ch03/bench/CMakeLists.txt`：

```cmake
add_executable(hako-bench
  main.cpp
  dataset.cpp
  open_close.cpp
)
target_link_libraries(hako-bench PRIVATE hako)
hako_set_options(hako-bench)

# 時間の良し悪しは見ない。最後まで動き、全方式が同じデータを読んだことだけを確かめる
hako_add_test(bench_smoke hako-bench open-close --smoke
  --dir "${CMAKE_CURRENT_BINARY_DIR}/smoke-data-$<CONFIG>")
```

### 段階1：いつも同じテストデータ

結果を比べるには、データが毎回同じでなければなりません。乱数の種（シード）から作れば、大きなファイルを配布しなくても、どの環境でも同じ内容ができます。

`code/ch03/bench/dataset.hpp`：

```cpp
#pragma once
// 測定用のファイル群。同じ指定からは、どの環境でも同じ内容ができる。
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace bench {

struct DatasetSpec {
    std::uint64_t file_size = 16 * 1024;
    std::uint32_t file_count = 1000;
    std::uint32_t files_per_dir = 100;
};

struct Dataset {
    DatasetSpec spec;
    std::vector<std::string> files; // ばらファイル。i番目の中身はarchiveのi番目と同じ
    std::string archive;            // 全ファイルをすき間なくつないだもの
    std::uint64_t checksum = 0;
};

// rootの下に作る。同じ指定で作り終えたものがあれば再利用する
Dataset prepare_dataset(const std::filesystem::path& root, const DatasetSpec& spec);

std::uint64_t checksum(std::span<const std::byte> bytes);

class Random { // splitmix64
public:
    explicit Random(std::uint64_t seed) : state_(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EB;
        return z ^ (z >> 31);
    }

private:
    std::uint64_t state_;
};

} // namespace bench
```

乱数に標準ライブラリの分布を使わないのは、`std::uniform_int_distribution`などの結果がライブラリの実装によって変わるためです。`splitmix64`は数行で書け、どの環境でも同じ値になります。

ファイルを作る部分は[dataset.cpp](../code/ch03/bench/dataset.cpp)にあります。作り終えた印として最後に`complete`というファイルを書き、次回からは再利用します。

### 段階2：2つのライブラリを同じ形で呼ぶ

標準C++には、ファイルを読む手段が2つあります。C++の`std::ifstream`と、Cの`std::fopen`です。両方を測れるように、同じ形の薄い型で包みます。

`code/ch03/bench/file_api.hpp`：

```cpp
#pragma once
// 比べる2つの標準ライブラリを、同じ形で呼べるようにする。
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <span>
#include <string>

namespace bench {

struct IfstreamFile {
    static constexpr const char* name = "ifstream";
    std::ifstream file;

    bool open(const std::string& path) {
        file.open(path, std::ios::binary);
        return file.is_open();
    }
    bool seek(std::uint64_t offset) {
        return static_cast<bool>(file.seekg(static_cast<std::streamoff>(offset)));
    }
    bool read(std::span<std::byte> out) {
        return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()),
                                           static_cast<std::streamsize>(out.size())));
    }
    void close() { file.close(); }
};

struct StdioFile {
    static constexpr const char* name = "fopen";
    std::FILE* file = nullptr;

    bool open(const std::string& path) {
        file = std::fopen(path.c_str(), "rb");
        return file != nullptr;
    }
    // fseekの位置はlong。Windowsでは32ビットなので、2 GiB以上のアーカイブには使えない
    bool seek(std::uint64_t offset) {
        return std::fseek(file, static_cast<long>(offset), SEEK_SET) == 0;
    }
    bool read(std::span<std::byte> out) {
        return std::fread(out.data(), 1, out.size(), file) == out.size();
    }
    void close() {
        std::fclose(file);
        file = nullptr;
    }
};

} // namespace bench
```

### 段階3：5つの方式

測定に必要なものをまとめた型と、内訳を測る関数です。

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
// split が true のときだけ、内訳の時計を動かす
template <class F>
void timed(bool split, double& sum, F&& work) {
    if (!split) {
        work();
        return;
    }
    const auto start = Clock::now();
    work();
    sum += since(start);
}
```

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
struct Job {
    const Dataset& data;
    const Order& order;
    std::span<std::byte> out; // 全ファイル分。i番目のファイルは常に同じ場所へ読む

    std::size_t size() const { return static_cast<std::size_t>(data.spec.file_size); }
    std::span<std::byte> slot(std::uint32_t i) const { return out.subspan(size() * i, size()); }
};
```

方式Aは、手順をそのまま書いたものです。

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
// A. 1個ずつ、開く → 読む → 閉じる
template <class File>
Sample method_a(const Job& job, bool split) {
    Sample s;
    for (const std::uint32_t i : job.order) {
        File file;
        timed(split, s.open, [&] { require(file.open(job.data.files[i]), "open"); });
        timed(split, s.read, [&] { require(file.read(job.slot(i)), "read"); });
        timed(split, s.close, [&] { file.close(); });
        ++s.opens;
        ++s.reads;
        s.bytes += job.size();
    }
    return s;
}
```

方式Bは、128個ずつまとめて開きます。1,000個を一度に開かないのは、同時に開ける数に上限があるからです。筆者のWindows機で調べると、次の結果でした。

```powershell
.\out\msvc\bench\Release\hako-bench.exe open-limit
```

```text
ifstream: 509 files open at once
fopen: 509 files open at once
```

MSVCのCランタイムの既定の上限は512個です。標準入力、標準出力、標準エラー出力の3つが最初から開いているので、残りは509個になります。`std::ifstream`も同じ数で止まったことから、内部で同じ仕組みを使っていると分かります。上限はOSと設定によって変わり、筆者のWSL2では10,237個でした。

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
// B. 先にまとめて開いておく。同時に開ける数に上限があるので、128個ずつ
template <class File>
Sample method_b(const Job& job, bool split) {
    constexpr std::size_t group = 128;
    Sample s;
    for (std::size_t first = 0; first < job.order.size(); first += group) {
        const auto part =
            std::span(job.order).subspan(first, std::min(group, job.order.size() - first));
        std::deque<File> files(part.size());
        timed(split, s.open, [&] {
            for (std::size_t k = 0; k < part.size(); ++k) {
                require(files[k].open(job.data.files[part[k]]), "open");
            }
        });
        timed(split, s.read, [&] {
            for (std::size_t k = 0; k < part.size(); ++k) {
                require(files[k].read(job.slot(part[k])), "read");
            }
        });
        timed(split, s.close, [&] {
            for (File& file : files) {
                file.close();
            }
        });
        s.opens += part.size();
        s.reads += part.size();
        s.bytes += part.size() * job.size();
    }
    return s;
}
```

方式Cは、Aの`open`をアーカイブに変え、位置の移動を加えたものです。

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
// C. アーカイブを、アセットごとに開く → シーク → 読む → 閉じる
template <class File>
Sample method_c(const Job& job, bool split) {
    Sample s;
    for (const std::uint32_t i : job.order) {
        File file;
        timed(split, s.open, [&] { require(file.open(job.data.archive), "open"); });
        timed(split, s.read, [&] {
            require(file.seek(job.data.spec.file_size * i) && file.read(job.slot(i)), "read");
        });
        timed(split, s.close, [&] { file.close(); });
        ++s.opens;
        ++s.reads;
        s.bytes += job.size();
    }
    return s;
}
```

DとEは、1回の要求の最大サイズだけが違います。

`code/ch03/bench/open_close.cpp`（抜粋）：

```cpp
// D. アーカイブを開いたまま、シークして読む
// E. Dと同じだが、番号が続いている範囲を最大1 MiBまでまとめて読む
template <class File>
Sample read_archive(const Job& job, bool split, std::size_t max_request) {
    Sample s;
    File file;
    timed(split, s.open, [&] { require(file.open(job.data.archive), "open"); });
    s.opens = 1;
    timed(split, s.read, [&] {
        for (std::size_t k = 0; k < job.order.size();) {
            const std::uint32_t first = job.order[k];
            std::size_t count = 1;
            while (k + count < job.order.size() && job.order[k + count] == first + count &&
                   (count + 1) * job.size() <= max_request) {
                ++count;
            }
            const std::size_t bytes = count * job.size();
            require(file.seek(job.data.spec.file_size * first) &&
                        file.read(job.out.subspan(job.size() * first, bytes)),
                    "read");
            ++s.reads;
            s.bytes += bytes;
            k += count;
        }
    });
    timed(split, s.close, [&] { file.close(); });
    return s;
}
```

順番を入れ替えて繰り返す部分、表とCSVに出力する部分は、[open_close.cpp](../code/ch03/bench/open_close.cpp)の`measure`にあります。

### 段階4：テスト

ベンチマークも、壊れていれば嘘の数字を出します。`--smoke`を付けると、小さなデータで全方式を実行し、全方式のチェック値が正解と一致することを確かめます。先ほどの`bench/CMakeLists.txt`で`bench_smoke`として登録したので、`ctest`のたびに確かめられます。**時間では合否を決めません。** ほかの処理の影響で揺れるため、時々失敗する信用できないテストになるからです。

## 測る

`code/ch03`で実行します。

```powershell
cmake --preset msvc
```

```powershell
cmake --build --preset msvc-release
```

```powershell
.\out\msvc\bench\Release\hako-bench.exe open-close --dir out\bench-data --csv out\ch03.csv
```

テストデータに約1.6 GBの空きが必要です。測り終えたら`out\bench-data`は消してかまいません。

### 測定環境

| 項目 | Windows | 参考：WSL2 |
|---|---|---|
| CPU、メモリ | Core i9-12900K、128 GB | 同じ機械 |
| OS | Windows 11 Pro 10.0.26300 | Ubuntu 24.04.4、カーネル 6.18 |
| ストレージ | NVMe SSD（WD SN850 2 TB） | 仮想ディスク |
| ファイルシステム | NTFS | ext4 |
| コンパイラ | MSVC 14.52、Release | GCC 13.3、Release |
| ウイルス対策 | Microsoft Defenderのリアルタイム検査が有効 | — |
| キャッシュの状態 | ウォーム | ウォーム |
| 反復 | 9回の中央値 | 9回の中央値 |

以下の数字は**この環境での結果**です。別の機械では変わります。WSL2は仮想マシンなので、実機のLinuxの値ではありません。すべての結果は[docs/bench/](../docs/bench/)のCSVにあります。

### 結果1：まとめるだけでは、ほとんど速くならない

16 KiBのファイル1,000個を、`fopen`で読んだ結果です。時間は**1ファイル当たりのマイクロ秒**です。内訳は別に測った値なので、足しても合計とぴったりは一致しません。

Windows：

| 方式 | 合計（最小〜最大） | 開く | 読む | 閉じる | 開いた回数 | 要求の回数 |
|---|---:|---:|---:|---:|---:|---:|
| A | 27.8（24.9〜35.6） | 15.0 | 8.0 | 5.1 | 1,000 | 1,000 |
| B | 26.7（23.4〜37.4） | 15.0 | 5.3 | 6.8 | 1,000 | 1,000 |
| C | 23.3（20.5〜31.9） | 12.9 | 5.7 | 4.5 | 1,000 | 1,000 |
| D | 4.5（4.2〜7.0） | 0.06 | 4.4 | 0.02 | 1 | 1,000 |
| E | 2.9（2.5〜3.3） | 0.05 | 2.8 | 0.01 | 1 | 16 |

AとCを見比べてください。1個にまとめても、アセットごとに開閉していれば、2割弱しか変わりません。大きく変わったのはDです。**速くなった理由は「まとめたこと」ではなく、「開閉をやめたこと」**でした。まとめることは、開閉をやめるための準備にすぎません。

内訳も予想を裏づけています。Aの約28マイクロ秒のうち、開く時間が約15、閉じる時間が約5で、合わせて7割を占めます。

BはAとほぼ同じです。開く作業をまとめて先に行っても、作業の総量は減らないからです。得をするのは、開いておく時間を、ロード画面のような待たせてもよい場面に移せるときです。

参考：WSL2

| 方式 | 合計（最小〜最大） | 開く | 読む | 閉じる | 開いた回数 | 要求の回数 |
|---|---:|---:|---:|---:|---:|---:|
| A | 2.8（2.7〜3.0） | 0.94 | 1.7 | 0.22 | 1,000 | 1,000 |
| B | 3.0（2.9〜3.1） | 0.83 | 1.9 | 0.33 | 1,000 | 1,000 |
| C | 2.4（2.3〜2.9） | 0.57 | 1.7 | 0.22 | 1,000 | 1,000 |
| D | 1.5（1.5〜1.7） | 0.01 | 1.5 | 0.00 | 1 | 1,000 |
| E | 1.2（1.2〜1.5） | 0.01 | 1.2 | 0.00 | 1 | 16 |

傾向は同じですが、開閉がWindowsよりずっと軽いので、差は小さくなります。この機械では、AとDの比がWindowsで約6倍、WSL2で約2倍でした。**同じ工夫でも、効き目はOSによって違います。**

### 結果2：大きなファイルでは得をしない

ファイルの大きさを変えた結果です（Windows、`fopen`、1ファイル当たりのマイクロ秒）。

| サイズ | 個数 | A | C | D | E | AとDの比 |
|---|---:|---:|---:|---:|---:|---:|
| 1 KiB | 1,000 | 23.3 | 18.0 | 1.4 | 0.12 | 16.3 |
| 4 KiB | 1,000 | 23.8 | 18.2 | 2.1 | 0.56 | 11.4 |
| 16 KiB | 1,000 | 27.8 | 23.3 | 4.5 | 2.9 | 6.2 |
| 64 KiB | 1,000 | 30.7 | 30.4 | 12.6 | 10.9 | 2.4 |
| 1 MiB | 256 | 122 | 204 | 179 | 179 | 0.7 |
| 16 MiB | 16 | 2,835 | 2,895 | 2,862 | 2,772 | 1.0 |

1 KiBではDがAの約16倍速く、64 KiBでは約2.4倍、16 MiBでは差がなくなりました。読む時間が増え、開閉の時間が埋もれるためです。

1 MiBでは、ばらファイルのほうが**速い**という結果になりました。`std::ifstream`で測っても同じ傾向でした。原因は特定できていません。まとめれば必ず速くなるわけではない、という例として、そのまま載せておきます。

### 結果3：効いた条件、効かなかった条件

16 KiBのファイルで、ほかの条件を1つずつ変えました（Windows、`fopen`、1ファイル当たりのマイクロ秒）。

| 条件 | A | D | E |
|---|---:|---:|---:|
| 基準（格納順） | 27.8 | 4.5 | 2.9 |
| ランダムな順 | 26.2 | 5.1 | 5.0 |
| ファイル数 100 | 21.7 | 2.5 | 1.0 |
| ファイル数 10,000 | 25.0 | 4.5 | 3.0 |
| 1ディレクトリに10個 | 25.2 | 4.3 | 2.6 |
| 1ディレクトリに1,000個 | 25.1 | 4.3 | 2.6 |

- **ランダムな順**では、Eの利点が消えてDと同じになりました。隣り合う範囲がなければ、まとめて読めないからです。アセットを読み込む順に並べておく価値がここにあります。第20章で扱います
- **ファイルの総数**と**1ディレクトリ当たりの数**は、この範囲ではほとんど影響しませんでした。「1つのディレクトリに大量のファイルを置くと遅い」という話を聞いたことがあるかもしれませんが、名前を指定して開くだけなら、1,000個では差が見えません

存在しないファイルを開こうとしたときは、失敗するだけで約12マイクロ秒かかりました。成功したときの「開く」の8割ほどです。「パッチのフォルダーを探し、なければ本体のフォルダーを探す」という作りにすると、毎回この費用を払うことになります。第10章と第26章で、この問題に戻ります。

### 結果4：`ifstream`と`fopen`は同じではない

方式Dを、2つのライブラリで比べます（1ファイル当たりのマイクロ秒）。

| サイズ | Windows `ifstream` | Windows `fopen` | WSL2 `ifstream` | WSL2 `fopen` |
|---|---:|---:|---:|---:|
| 1 KiB | 1.4 | 1.4 | 0.35 | 0.17 |
| 4 KiB | 3.2 | 2.1 | 0.46 | 0.45 |
| 16 KiB | 10.2 | 4.5 | 1.5 | 1.5 |
| 64 KiB | 36.9 | 12.6 | 6.3 | 6.3 |
| 1 MiB | 577 | 179 | 95.1 | 95.1 |
| 16 MiB | 9,006 | 2,862 | 1,524 | 1,493 |

Windowsでは、大きな読み込みで`ifstream`が`fopen`の約3倍かかりました。WSL2では差がありません。

理由は、MSVCの標準ライブラリのソースコードを読むと分かります。`ifstream::read`から呼ばれる`basic_filebuf::xsgetn`は、要求がどれだけ大きくても、4,095バイトずつに分けて`fread`を呼んでいます。改行の変換に関する`fread`の挙動を避けるため、という説明が添えられています。

この結果から「`ifstream`は遅い」と一般化するのは誤りです。正しくは「MSVC 14.52の`ifstream`は、大きな読み込みで`fopen`より遅かった」です。

## コールドの状態を測るには

プレイヤーが最初にゲームを起動するとき、データはまだメモリに載っていません。本当に知りたいのはコールドの速さかもしれませんが、標準C++には、ページキャッシュを捨てる手段がありません。OSごとに、プログラムの外で準備します。

| OS | 方法 | 注意 |
|---|---|---|
| Windows | 再起動の直後に測る | 起動直後は、裏でほかの処理も動いている |
| Linux | `sync`のあと、管理者権限で`/proc/sys/vm/drop_caches`に`3`を書く | 仮想マシンでは、ホスト側のキャッシュが残る |
| macOS | 管理者権限で`purge`を実行する | 初期状態に近づけるもので、完全な保証はない |

`hako-bench`は最初の1周を捨てるので、そのままではコールドの測定に使えません。演習2で改造します。

筆者は、再現できるコールドの状態を作れたと確認できていないので、本書のこの時点では数値を載せません。

## 設計を振り返る

「独自のファイルシステムを持つべきか」という問いに、測定結果から答えてみます。

| 状況 | 判断 |
|---|---|
| 数十KiB以下のアセットが何千個もある | 開閉をやめる効果が大きい |
| 数MiB以上の動画や音楽が中心 | 速さの面では得がない。ばらのままでよい |
| Windowsが主な対象 | 開閉が重いので、効果が出やすい |
| 読み込む順番が決まっている | 並べて置けば、要求の回数も減らせる |

速さのほかにも、独自のファイルシステムを持つ理由はあります。圧縮（第21〜23章）、パッチの小ささ（第25〜31章）、壊れないセーブ（第40〜49章）、OSによるファイル名の違いの吸収（第5、8章）です。逆に、開発中に画像を1枚差し替えるだけでアーカイブを作り直すのは不便です。そのため、本書ではばらファイルも同じ入口から読めるようにします。

残っている制約もあります。`StdioFile::seek`は、位置を`long`で受け取る`std::fseek`を使っています。Windowsの`long`は32ビットなので、2 GiB以上のアーカイブを扱えません。`std::ifstream`ならこの制限はありません。速さと大きさの両方を満たす方法は、第51章で用意します。

## 演習

1. **確認**：自分の機械で測り、AとDの比が2を切るのは、ファイルサイズがいくつのときかを調べてください。
2. **改造**：最初の1周だけを測る`--cold`オプションを加え、1つの方式だけを選んで実行できるようにしてください。なぜ1回の起動で1方式しか測ってはいけないのかも考えてください。
3. **設計**：ゲームのあるステージが、4 KiBの設定ファイル500個と、8 MiBの音楽1個を読みます。何をまとめ、何をばらのままにしますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Microsoft Learn：_setmaxstdio](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/setmaxstdio)
- [Microsoft Learn：fseek、_fseeki64](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/fseek-fseeki64)
- [Linuxカーネル文書：/proc/sys/vm/（drop_caches）](https://docs.kernel.org/admin-guide/sysctl/vm.html)
- [purge(8)（macOSのマニュアルの写し）](https://keith.github.io/xcode-man-pages/purge.8.html)
- MSVC 14.52の標準ライブラリ、`include/__msvc_filebuf.hpp`の`xsgetn`
