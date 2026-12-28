# 第52章　総合ベンチマーク

## この章で作るもの

これまでの測定は、章ごとに、1つの工夫の効果を見るものでした。この章では、同じ中身を、すべての方式で、同じ手順で読みます。

- ばらファイル
- 無圧縮のアーカイブと、LZ4で圧縮したアーカイブ
- 本体に、追加アーカイブを重ねたもの

比べる相手として、第15章で先送りした**メモリマップ（memory mapping）**も加えます。第16章で残した「1 MiBのファイルでは、アーカイブのほうが遅かった」という謎も、ここで調べます。

## 問題：部分の結果を足しても、全体の結果にはならない

第16章では1 KiBのファイルを読むのが約16倍速く、第23章では圧縮で読む量が減り、第36章では要求をまとめて速くなりました。では、全部を合わせると何倍でしょうか。掛け算では求められません。それぞれ、ファイルの大きさも、読み方も、測ったときの保存先も違うからです。

ゲームで使う形のまま、全体を測る必要があります。

## 考え方

### 条件をそろえる

`code/ch52/bench/overall.cpp`は、第5部で使った「小さなゲーム」の第2版を、6通りの形で保存します。1,001個、合計43.2 MiBのファイルです。中身はどれも同じで、読んだ後に、手本と1バイトずつ比べます。

それぞれについて、4つの時間を測ります。

- **mount**：読める状態にするまで
- **in order**：名前の順に、1個ずつ開いて読み、閉じる
- **random**：順番を混ぜて、同じことをする
- **streamer**：混ぜた順のまま、全部を`Streamer`に頼み、最後の1個が届くまで。I/Oスレッド4個、展開スレッド2個

### メモリマップ

`read`は、OSのページキャッシュから、プログラムの用意したメモリへ、内容を写します。メモリマップは、ページキャッシュを、プログラムのメモリの一部として直接見せる仕組みです。

```text
read         ：[ドライブ] → [ページキャッシュ] → 写す → [プログラムのメモリ]
メモリマップ ：[ドライブ] → [ページキャッシュ] ＝ [プログラムのメモリ]
```

無圧縮のデータなら、写さずにそのまま使えます。触った部分だけが読み込まれるので、開く時間も、大きさによりません。

うまい話には、代償があります。

- **いつ読むかを選べない。** まだ読まれていない場所に触ると、そのスレッドは、読み終わるまで止まる。メインスレッドで触れば、フレームが止まる
- **失敗を`Error`で受け取れない。** 読めなかったとき、Windowsでは例外（C++の例外ではない）、POSIXではシグナルが起こり、ふつうはプログラムが終わる
- **OS別のコードが要る**

## 実装

`code/ch52`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `platform/include/hako/mapped_file.hpp` | メモリマップを使う、読み取り専用の保存先 |
| `platform/windows/mapped_file.cpp`、`platform/posix/mapped_file.cpp` | OSごとの実装 |
| `bench/overall.cpp` | 総合ベンチマーク |

### 段階1：メモリマップを、BlockDeviceにする

`code/ch52/platform/include/hako/mapped_file.hpp`（抜粋）：

```cpp
// 読み取り専用。[任意]
//
// 中身は、触ったときに初めて読み込まれる。その読み込みに失敗すると、Errorにはならず、
// プログラムが止まる。壊れることや、抜かれることのない保存先だけで使う
class MappedFile : public BlockDevice {
public:
    static Result<std::unique_ptr<MappedFile>> open(const std::filesystem::path& path);
    ~MappedFile() override;
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    // このオブジェクトがあるあいだ有効
    ByteSpan bytes() const { return bytes_; }

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override;
    Status write_at(std::uint64_t, ByteSpan) override { return fail(Error::invalid_argument); }
    Status flush() override { return {}; }
    std::uint64_t size() const override { return bytes_.size(); }
    Status resize(std::uint64_t) override { return fail(Error::invalid_argument); }
    DeviceCaps caps() const override { return {.concurrent_read = true}; }

private:
    explicit MappedFile(ByteSpan bytes) : bytes_(bytes) {}
    ByteSpan bytes_;
};
```

`read_at`は、写像した場所から写すだけです。これで、`ArchiveFs`をそのまま使って、ほかの方式と比べられます。

`code/ch52/platform/posix/mapped_file.cpp`（抜粋）：

```cpp
Result<std::unique_ptr<MappedFile>> MappedFile::open(const std::filesystem::path& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return fail(errno == ENOENT ? Error::not_found : Error::io);
    }
    struct stat info{};
    void* view = MAP_FAILED;
    if (fstat(fd, &info) == 0 && info.st_size > 0) { // 空のファイルは写像できない
        view = mmap(nullptr, static_cast<std::size_t>(info.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    }
    close(fd); // 写像は、閉じた後も残る
    if (view == MAP_FAILED) {
        return fail(Error::io);
    }
    return std::unique_ptr<MappedFile>(new MappedFile(
        {static_cast<const std::byte*>(view), static_cast<std::size_t>(info.st_size)}));
}
```

写さずに使う利点は、`bytes`を直接使ったときにだけ得られます。`BlockDevice`として使う限り、最後の1回の写しは残ります。

### 段階2：順番を入れ替えながら測る

第3章からの約束どおり、方式の順番を1周ごとに入れ替え、最初の1周は捨てます。

`code/ch52/bench/overall.cpp`（抜粋）：

```cpp
    for (int round = 0; round <= rounds; ++round) {
        for (std::size_t m = 0; m < methods.size(); ++m) {
            Method& method = methods[(m + static_cast<std::size_t>(round)) % methods.size()];
            auto start = Clock::now();
            hako::Vfs vfs(method.mount(dir));
            const double mount_ms = ms_since(start);
            const double in_order_ms = read_all(vfs, in_order);
            const double random_ms = read_all(vfs, shuffled);
```

## 結果

```powershell
.\out\msvc\bench\Release\hako-bench.exe overall --rounds 15
```

| method | mount ms | in order ms | random ms | streamer ms |
|---|---:|---:|---:|---:|
| loose files | 2.12 | 44.1 | 44.7 | 22.6 |
| archive, stored, fstream | 0.24 | 26.7 | 30.2 | 26.9 |
| archive, stored, native | 0.12 | 11.0 | 13.1 | 6.2 |
| archive, stored, mapped | 0.15 | 15.4 | 3.9 | 3.9 |
| archive, LZ4, native | 0.14 | 14.5 | 16.2 | 7.7 |
| base + patch, LZ4, native | 0.17 | 14.5 | 16.3 | 7.7 |

この環境のWindowsでの、15周の中央値です。どの方式も、ページキャッシュに載った状態です。同じ測定をもう一度行ったところ、読み込みの時間の違いは、大きいものでも5%ほどでした。

**保存先を替えた効果が、いちばん大きく出ました。** 無圧縮のアーカイブを順に読む時間は、`std::fstream`の26.7ミリ秒から、OS別の実装で11.0ミリ秒になりました。ばらファイルの44.1ミリ秒と比べると、約4倍です。ばらファイルも`std::ifstream`で読んでいるので、この4倍には、まとめた効果と、保存先を替えた効果の両方が入っています。

**圧縮すると、少し遅くなります。** 11.0ミリ秒が14.5ミリ秒です。どのデータもページキャッシュに載っているので、読む量が減る利点はほとんど現れず、展開の時間だけが加わります。`Streamer`で並行に進めると、7.7ミリ秒まで縮み、無圧縮との差は1.5ミリ秒です。

**パッチを重ねても、遅くなりません。** 単独のアーカイブと、ほぼ同じ時間です。第26章で、マウントのときに1つの表へまとめた効果です。

**メモリマップは、2回目が速くなりました。** `in order`は15.4ミリ秒、その後に読む`random`は3.9ミリ秒です。順番の違いではなく、初めて触るページごとに、OSが対応を付ける仕事をするためと考えられます。ゲームの読み込みは、ほとんどが「初めて触る」場合なので、比べるなら`in order`の値です。

### 1 MiBで遅かった理由

第16章では、1 MiBのファイルを、ばらファイルから読むほうが、アーカイブから読むより速いという結果でした。今度は、間にある仕組みをできるだけ外し、保存先だけを入れ替えて比べます。

| 1024 KiB files | us per file | min | max |
|---|---:|---:|---:|
| loose, fstream | 551 | 526 | 578 |
| archive, fstream | 630 | 619 | 644 |
| loose, native | 125 | 120 | 141 |
| one large file, native | 204 | 193 | 381 |
| archive, native | 243 | 222 | 460 |
| archive, mapped | 367 | 338 | 568 |

OS別の実装でも、ばらファイルのほうが速く、125マイクロ秒と243マイクロ秒でした。間を埋めるために、`one large file, native`という行を加えてあります。アーカイブと同じファイルから、目次を使わず、1 MiBを1回の要求で読んだ時間です。

- **125 → 204マイクロ秒**：同じ1 MiBを1回で読んでも、64 MiBの1個のファイルから読むほうが遅い。`hako`の処理は、まだ何も入っていない
- **204 → 243マイクロ秒**：アーカイブは、64 KiBのチャンクごとに、16回に分けて読む。その分が加わる

つまり、差の約3分の2は、Windowsでの、大きな1個のファイルの読み方から来ていました。中身の位置がページの境目からずれているせいかもしれないと考え、位置を変えて別に測りましたが、差はありませんでした。その先のOSの中の理由は、突き止めていません。どちらもページキャッシュからの読み込みなので、ドライブから読むときに同じ差が出るとは限りません。

残りの約3分の1は、続いているチャンクを1回の要求で読めば減らせます。`Streamer`には、すでにその仕組みがあります（第36章）。そのまま読む`ArchiveFs::read`には、加えませんでした。1 MiBあたり約40マイクロ秒の差のために、2つ目の仕組みを持つ必要はないと判断したからです。

## テスト

`MappedFile`のテストは、`hako-native-tests`に加えました。

```powershell
.\out\msvc\tests\Release\hako-native-tests.exe mapped
```

```text
[ ok ] mapped file: the same bytes as the file
1 run, 0 failed
```

ベンチマークは、CIでは小さなデータで動かします。確かめるのは、最後まで動き、全部の方式が同じ中身を読んだことだけです。時間の良し悪しは、ほかの仕事も動いているCIの機械では判断できません。

## 設計を振り返る

**この結果は、いちばん大切な場合を測っていません。** 遊ぶ人が最初に起動したとき、データはページキャッシュにありません。圧縮や並べ替えの効果は、遅い保存先ほど大きくなります。コールド状態は、第3章で説明した方法で、自分の環境で測ってください。本書では測っていないので、数字は載せません。

**`Streamer`の目的は、合計時間を縮めることではありません。** メインスレッドを止めずに読むことです。キャッシュに載ったデータを全部読むだけなら、1個ずつ読むほうが速いこともあります。

**どの方式を選ぶかは、読む速さだけでは決まりません。** 配布の量、更新の手間、作る時間、調べやすさも関係します。開発中はばらファイル、配布ではアーカイブという組み合わせを、`Vfs`が支えています。

**メモリマップを、本書の標準にはしません。** 失敗を`Error`で返すという約束を守れないからです。開発用のツールや、読み取り専用の大きな目次には、よい道具です。

## 演習

1. **確認**：この章の表で、LZ4の行は、無圧縮より時間がかかっています。それでも、配布するゲームで圧縮を選ぶ理由を、2つ挙げてください。
2. **改造**：`overall`に、`ChunkCache`を付けた行を加えてください。どの列が変わり、どの列が変わらないと思いますか。測る前に予想を書いてください。
3. **設計**：自分のゲームで「読み込みが遅い」と言われました。この章のような総合ベンチマークと、1つの部分だけを測るベンチマークの、どちらから始めますか。どう使い分けますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [Microsoft Learn：Reading and Writing From a File View](https://learn.microsoft.com/en-us/windows/win32/memory/reading-and-writing-from-a-file-view)
- [Linux man-pages：mmap(2)](https://man7.org/linux/man-pages/man2/mmap.2.html)
