# 第53章　総合テスト

## この章で作るもの

章ごとに書いてきたテストを、もう一段厳しくします。

- 乱数で操作を作り、いくつもの部品を組み合わせて動かし続ける`hako-stress`
- 読み込みがときどき失敗する保存先`FlakyDevice`
- 全部のテストを、検査機能の違うビルドで動かす手順

## 問題：40個のテストが、見逃していた

この本を書いている間に、第37章の`Streamer`で、テストをすり抜けた間違いがありました。展開を待つデータの置き場所がいっぱいで、しかも別のスレッドがちょうど返した瞬間に限り、待てばよいのに`over_budget`で失敗していました。

全部のテストに成功していました。しかも、同じテストを何度も繰り返したとき、まれにだけ失敗しました。

もう1つ、第34章のテストそのものにも間違いがありました。「途中の1個だけを通す」と決めつけていたため、別のスレッドが素早く次の読み込みを始めると、テストが永遠に止まりました。これも、全体を何十回か繰り返して、初めて見つかりました。

人が考えて書くテストは、人が思いついた場合しか試しません。

## 考え方

### 手本と比べる

乱数で操作を作ると、正しい答えを、あらかじめ書いておくことができません。そこで、同じ操作を、**単純で遅くても、間違えようのない手本**にも行います。

本書の手本は、名前から中身を引く`std::map<std::string, std::string>`です。`ArchiveFs`や`SaveFs`がどんなに複雑でも、外から見た動作は、この`std::map`と同じになるはずです。

```mermaid
flowchart LR
    seed["シード"] --> ops["でたらめな操作"]
    ops --> real["本物<br/>アーカイブ、パッチ、キャッシュ"]
    ops --> model["手本<br/>std::map"]
    real --> cmp{"同じか"}
    model --> cmp
```

### 必ず再現できるようにする

失敗を1度見つけても、もう一度起こせなければ、直せません。操作は、全部シードから決めます。失敗したときは、同じことをもう一度行うための命令を表示します。

`std::uniform_int_distribution`などの分布の型は使いません。標準ライブラリによって結果が違うからです。`std::mt19937_64`の出す値は、規格で決まっています。

スレッドの進み方だけは、シードで決められません。スレッドの問題は、何度も回すことと、次の検査機能で補います。

### 検査機能の役割分担

| ビルド | 見つけるもの |
|---|---|
| Debug | `assert`で書いた前提の破れ |
| AddressSanitizer | 配列の外への読み書き、解放した後の使用 |
| UndefinedBehaviorSanitizer | 桁あふれ、間違った型での読み取りなどの未定義動作 |
| ThreadSanitizer | ロックを忘れた共有 |
| Release | 最適化した、配布する形での動作 |

同時に使えない組み合わせがあるので、ビルドを分けます。ThreadSanitizerは、MSVCにはありません。Linuxで動かします。

## 実装

`code/ch53`は、前章の完成状態に次の変更を加えたものです。ライブラリは変わりません。

| ファイル | 内容 |
|---|---|
| `tests/stress.cpp` | 3つの場面を繰り返す`hako-stress` |
| `tests/flaky_device.hpp` | 読み込みに失敗する保存先 |

### 場面1：アーカイブとパッチ

中身を作り、アーカイブにし、変更を重ねます。版が進むたびに、追加アーカイブを重ねたものと、差分から組み立てたものの両方を確かめます。

`code/ch53/tests/stress.cpp`（抜粋）：

```cpp
// アーカイブを作り、追加アーカイブと差分で、次の版にする
void archives(Random& random) {
    Contents contents;
    change(contents, random);
    const hako::ArchiveOptions options{.asset_align = 1u << random.below(13),
                                       .chunk_size = random.one_in(2) ? 4096u : 65'536u,
                                       .compress = !random.one_in(4)};
    auto old_files = to_fs(contents);
    const auto base = pack(*old_files, options);
    const auto cache = std::make_shared<hako::ChunkCache>(random.below(500'000));
    std::vector<std::shared_ptr<hako::ArchiveFs>> layers{
        hako::ArchiveFs::mount(base, cache).value()};
    compare(layers[0], contents, random);

    auto before = base;
    for (int version = 0; version < 3; ++version) {
        change(contents, random);
        const auto new_files = to_fs(contents);
        const auto top = hako::PatchedFs::mount(layers).value();
        const auto layer = std::make_shared<hako::MemoryDevice>();
        require(hako::pack_patch(*old_files, top->id(), *new_files, *layer, options).has_value());
        layers.push_back(hako::ArchiveFs::mount(layer, cache).value());
        compare(hako::PatchedFs::mount(layers).value(), contents, random);

        const auto after = pack(*new_files, options);
        hako::MemoryDevice patch;
        hako::MemoryDevice rebuilt;
        require(hako::make_binary_patch(before, after, patch).has_value());
        require(hako::apply_binary_patch(before, patch, rebuilt).has_value());
        require(std::ranges::equal(rebuilt.bytes(), after->bytes()));
        old_files = new_files;
        before = after;
    }
}
```

ファイルの大きさには、0、4,095、4,096、65,536、65,537といった境目を、わざと多く混ぜています。間違いは、境目に集まるからです。

### 場面2：失敗する読み込み

`code/ch53/tests/flaky_device.hpp`（抜粋）：

```cpp
// read_atは[任意]。innerも、同時に読めること
class FlakyDevice : public hako::BlockDevice {
public:
    explicit FlakyDevice(std::shared_ptr<hako::BlockDevice> inner) : inner_(std::move(inner)) {}

    // 平均でone_in回に1回、失敗するようにする。0なら失敗しない
    void fail_one_in(std::uint64_t one_in) { one_in_ = one_in; }

    hako::Status read_at(std::uint64_t offset, hako::MutableByteSpan dst) override {
        const std::uint64_t count = reads_.fetch_add(1);
        // 乗算でかき混ぜ、規則的にならないようにする
        if (one_in_ != 0 && (count * 0x9E3779B97F4A7C15 >> 32) % one_in_ == 0) {
            return hako::fail(hako::Error::io);
        }
        return inner_->read_at(offset, dst);
    }
    hako::Status write_at(std::uint64_t offset, hako::ByteSpan src) override {
        return inner_->write_at(offset, src);
    }
    hako::Status flush() override { return inner_->flush(); }
    std::uint64_t size() const override { return inner_->size(); }
    hako::Status resize(std::uint64_t size) override { return inner_->resize(size); }
    hako::DeviceCaps caps() const override { return inner_->caps(); }

private:
    std::shared_ptr<hako::BlockDevice> inner_;
    std::atomic<std::uint64_t> reads_ = 0;
    std::uint64_t one_in_ = 0;
};
```

この保存先から、100個の要求を、取り消しや優先度の変更を混ぜて読みます。確かめるのは次の3つです。

- 完了は、必ず1回だけ届く
- 成功したなら、中身は正しい
- 失敗したなら、理由は`io`か`canceled`

4回に1回は、途中で`Streamer`を破棄します。

### 場面3：確定と停電

第47章のでたらめなテストに、いくつもの変更をまとめるトランザクションと、`check_save`による検査を加えました。書き込みが切れる単位も、64〜512バイトの間で変えます。

`code/ch53/tests/stress.cpp`（抜粋）：

```cpp
        image = device->after_power_loss(random.below(1000), std::size_t{512} >> random.below(4));
        const auto again = std::make_shared<hako::MemoryDevice>(image);
        require(hako::check_save(*again)->problems.empty());
        const auto found = contents_of(image);
        require(found == confirmed || found == attempted);
        confirmed = *found;
```

## 実行する

```powershell
.\out\msvc\tests\Release\hako-stress.exe
```

```text
60 runs, 0 failed
```

これは、ふだんのテストに入れてある短い形です。時間を決めて、長く回すこともできます。

```powershell
.\out\msvc\tests\Release\hako-stress.exe --minutes 10
```

本書では、WSL2の上で1分間（1,842回）動かし、失敗がないことを確かめました。

失敗した場合の出力も見ておきましょう。`ChunkCache`の鍵から、アーカイブの番号をわざと外してみます。重ねたアーカイブどうしで、別のチャンクを取り違える間違いです。

```text
archives: failed at line 97
to repeat: hako-stress --only archives --seed 1 --count 1
```

2行目の命令で、同じ失敗を何度でも起こせます。

### 全部のビルドで動かす

Windowsでは、次の3つです。

```powershell
ctest --preset msvc-debug
```

```powershell
ctest --preset msvc-release
```

```powershell
ctest --preset msvc-asan
```

LinuxとmacOSでは、`gcc-debug`、`gcc-release`、`clang-asan`、`clang-tsan`などを使います。`.github/workflows/ci.yml`は、これらを3つのOSで順に動かす設定です。

本書の執筆環境では、WindowsとWSL2のUbuntuで確かめました。macOSと、GitHub Actionsの上では、まだ動かしていません。

## 設計を振り返る

**乱数のテストは、ふつうのテストの代わりにはなりません。** 失敗したとき、何が問題なのかは教えてくれません。見つけた間違いは、小さなテストに書き直して、章のテストに加えます。第37章の間違いも、そうしました。

**何分動かせば十分か、という基準はありません。** ふだんは数秒、夜の間に1時間、発売前には一晩というように、使える時間に合わせて回します。同じシードを繰り返しても、新しいことは分かりません。毎回、違うところから始めてください。

**試していない場面もあります。** 本物のファイルに対する失敗、いっぱいになったドライブ、メモリ不足は、含まれていません。悪意のある入力を作って試す方法は、付録Gで説明します。

**テスト用のコードも、間違えます。** 冒頭の2つ目の例は、テストの側の間違いでした。「まれに失敗する」テストを、もう一度動かして成功したからと放っておくと、本物の間違いも一緒に見逃します。

## 演習

1. **確認**：`hako-stress`が`--seed 731`で失敗しました。直した後、シード731だけを動かして成功しました。これで十分ですか。ほかに何をしますか。
2. **改造**：`SaveFs`の場面に、読み込みの失敗を加えてください。`check_save`や`mount`は、どう動くべきですか。
3. **設計**：自分のゲームで、手本と比べるテストができそうな部分を1つ選んでください。手本は、どんな形になりますか。

解答例は[付録E](appendix-e.md)にあります。
