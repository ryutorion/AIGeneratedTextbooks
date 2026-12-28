# 付録G　悪意のある入力への対策

本編のコードは、**入力が正しいことを前提**にしています。アーカイブは自分たちのツールが作り、偶然の破損は、配布のときのハッシュや`hako-inspect`で見つけます。`assert`は開発中の間違いを見つけるためのもので、Releaseビルドでは消えます。

この前提は、次のものには当てはまりません。

- 遊ぶ人が入れる、ほかの人の作ったmod
- インターネットから手に入れた、改造されたセーブデータ
- 途中ですり替えられた更新データ

この付録では、信用できない入力を受け取る入口で、何を確かめるかを説明します。コードは`code/appendix-g`にあります。

## 偶然の破損と、わざと作られたデータは違う

| | 偶然の破損 | わざと作られたデータ |
|---|---|---|
| CRC、XXH64、MurmurHash3 | ほぼ見つけられる | **役に立たない**。中身に合わせて計算し直せる |
| 範囲の外を指す位置 | めったにない | 最初に試される |
| 展開すると巨大になる | 起こらない | 小さなファイルで簡単に作れる |
| `../`を含む名前 | 起こらない | 簡単に作れる |

範囲の外を読み書きできると、ゲームが止まるだけでは済みません。遊んでいる人のコンピューターで、別のプログラムを動かされるおそれがあります。

## 検査は、入口で1回だけ

読むたびに確かめる必要はありません。取り込みのときに全部を確かめ、合格したものだけを、ふだんのコードに渡します。

```mermaid
flowchart LR
    mod["受け取ったファイル"] --> copy["自分だけが書ける<br/>場所へ写す"] --> check{"検査"}
    check -->|"合格"| use["ArchiveFsで開く"]
    check -->|"不合格"| no["断る"]
```

先に写すのは、検査の後で中身を差し替えられないようにするためです。

`code/appendix-g/archive_check.hpp`：

```cpp
#pragma once
// 信用できないアーカイブを、ArchiveFsに渡してもよいか、初めに1回だけ調べる。
#include "hako/block_device.hpp"

namespace hako {

// ゲームが受け入れる大きさの上限。形式としては正しくても、これを超えるものは断る
struct ArchiveLimits {
    std::uint64_t file_size = std::uint64_t{1} << 30;
    std::uint32_t entry_count = 100'000;
    std::uint32_t chunk_size = 1 << 20;
    std::uint64_t one_file = std::uint64_t{256} << 20; // 展開後の、1個のファイル
    std::uint64_t all_files = std::uint64_t{4} << 30;  // 展開後の、全部の合計
};

// 成功したら、mountも、その後の読み込みも、範囲の外には触らない。
// 調べた後で書き換えられないように、自分だけが書ける場所へ写してから呼ぶ
Status check_untrusted(BlockDevice& device, const ArchiveLimits& limits = {});

// lz4_decompressに渡しても、範囲の外を読み書きせず、ちょうどplain_sizeバイトになるか
bool lz4_is_safe(ByteSpan packed, std::size_t plain_size);

} // namespace hako
```

失敗の理由は、どれも`corrupt`にしました。どこで見つかったかを細かく知らせても、作った人の手がかりになるだけです。開発中に知りたければ、ログに残してください。

### 範囲と桁あふれ

位置と長さが範囲に収まるかを、次のように確かめたとします。

```text
if (offset + size <= file_size) // 間違い
```

`offset`が`0xFFFF'FFFF'FFFF'FFF0`で、`size`が32だと、足した結果は16に戻り、検査を通ってしまいます。引き算の形にします。

`code/appendix-g/archive_check.cpp`（抜粋）：

```cpp
// beginからcount個が、sizeの範囲に収まるか。足し算をしないので、桁あふれしない
constexpr bool fits(std::uint64_t begin, std::uint64_t count, std::uint64_t size) {
    return begin <= size && count <= size - begin;
}
```

掛け算にも、同じ問題があります。個数は32ビットなので、64ビットに広げてから掛けます。

`code/appendix-g/archive_check.cpp`（抜粋）：

```cpp
// ヘッダーの数字だけを見て、目次を読んでもよいか決める
Result<Toc> read_toc(BlockDevice& device, const ArchiveLimits& limits) {
    Toc toc;
    const auto header = read_header<ArchiveHeader>(device, 0, archive_magic, archive_version);
    HAKO_TRY(header);
    toc.header = *header;
    const ArchiveHeader& h = toc.header;
    // 個数は32ビットなので、64ビットで掛けて足せば、桁あふれしない
    const std::uint64_t toc_size = std::uint64_t{h.entry_count} * sizeof(EntryRecord) +
                                   std::uint64_t{h.dir_count} * sizeof(DirRecord) +
                                   std::uint64_t{h.chunk_count} * sizeof(ChunkRecord) +
                                   h.names_size +
                                   std::uint64_t{h.slot_count} * sizeof(std::uint32_t);
    if (h.file_size != device.size() || h.file_size > limits.file_size ||
        h.toc_offset < sizeof(h) || h.toc_size != toc_size ||
        !fits(h.toc_offset, h.toc_size, h.file_size) || h.entry_count > limits.entry_count ||
        h.dir_count == 0 || h.chunk_size == 0 || h.chunk_size > limits.chunk_size ||
        !std::has_single_bit(h.slot_count) || h.slot_count <= h.entry_count) {
        return fail(Error::corrupt);
    }
    auto bytes = read_bytes(device, h.toc_offset, static_cast<std::size_t>(h.toc_size));
    HAKO_TRY(bytes);
    ByteSpan rest = *bytes;
    HAKO_TRY(take(rest, h.entry_count, toc.entries));
    HAKO_TRY(take(rest, h.dir_count, toc.dirs));
    HAKO_TRY(take(rest, h.chunk_count, toc.chunks));
    toc.names.assign(reinterpret_cast<const char*>(rest.data()), h.names_size);
    rest = rest.subspan(h.names_size);
    HAKO_TRY(take(rest, h.slot_count, toc.slots));
    return toc;
}
```

大切なのは順番です。個数に応じてメモリを確保する前に、その個数が、ファイルの大きさと合っているかを確かめています。「項目が40億個ある」と書かれた128バイトのファイルに、128 GBのメモリを用意してはいけません。

### 名前

アーカイブの中の名前も、外から来た文字列です。第5章の`VPath::parse`に通し、結果が元と同じになることを確かめます。`..`で根の外へ出る名前も、`CON`のように特別な意味を持つ名前も、ここで断られます。

アーカイブの中だけで読むなら、`../`があっても、目次で見つからないだけです。**ファイルに取り出すとき**に、本当の危険になります。取り出すツールは、必ず、この検査の後に置いてください。

### 輪になったディレクトリ

ディレクトリAの子がB、Bの子がAになっていると、一覧をたどる処理が終わりません。本書の形式では、子は必ず親より後ろに、すき間なく並びます。その並びになっているかを確かめれば、輪は作れません。

`code/appendix-g/archive_check.cpp`（抜粋）：

```cpp
// ディレクトリが、輪も抜けもない木になっていて、名前が重ならないか
Status check_tree(const Toc& toc) {
    std::set<std::string_view> dirs;
    for (const DirRecord& dir : toc.dirs) {
        const auto name = name_of(toc, dir);
        HAKO_TRY(name);
        dirs.insert(*name);
    }
    if (!name_of(toc, toc.dirs[0])->empty()) {
        return fail(Error::corrupt);
    }
    std::uint32_t next_entry = 0; // 子は、親の順に、すき間なく並ぶ
    std::uint32_t next_dir = 1;
    for (std::uint32_t d = 0; d < toc.dirs.size(); ++d) {
        const DirRecord& dir = toc.dirs[d];
        const std::string_view parent = *name_of(toc, dir);
        if (d >= next_dir || // まだだれの子にもなっていない
            (dir.entry_count > 0 && dir.first_entry != next_entry) ||
            (dir.dir_count > 0 && dir.first_dir != next_dir) ||
            !fits(next_entry, dir.entry_count, toc.entries.size()) ||
            !fits(next_dir, dir.dir_count, toc.dirs.size())) {
            return fail(Error::corrupt);
        }
        std::string_view last;
        for (std::uint32_t i = 0; i < dir.entry_count; ++i) {
            const auto name = name_of(toc, toc.entries[next_entry++]);
            HAKO_TRY(name);
            if (name->empty() || parent_of(*name) != parent || *name <= last ||
                (toc.entries[next_entry - 1].flags != entry_removed && dirs.contains(*name))) {
                return fail(Error::corrupt);
            }
            last = *name;
        }
        last = {};
        for (std::uint32_t i = 0; i < dir.dir_count; ++i) {
            const std::string_view name = *name_of(toc, toc.dirs[next_dir++]);
            if (name.empty() || parent_of(name) != parent || name <= last) {
                return fail(Error::corrupt);
            }
            last = name;
        }
    }
    return next_entry == toc.entries.size() && next_dir == toc.dirs.size() ? Status()
                                                                           : fail(Error::corrupt);
}
```

検索用の索引にも、終わらない場合があります。空きが1つもないと、見つからない名前を永遠に探し続けます。`check_slots`で、空きがあることを確かめています。

### 展開後の大きさ

LZ4では、小さなデータが約250倍まで大きくなります。同じチャンクを何度も指せば、さらに増えます。1個のファイルと、全部の合計の、両方に上限を付けます。

展開する処理`lz4_decompress`は、`assert`のほかには何も確かめません。展開する前に、同じ手順をたどって、範囲の外に触らないことだけを確かめる関数を用意しました。

`code/appendix-g/archive_check.cpp`（抜粋）：

```cpp
bool lz4_is_safe(ByteSpan packed, std::size_t plain_size) {
    std::size_t in = 0;
    std::size_t out = 0;
    // 15に続く長さを足す。上限を超えたら、そこでやめる
    const auto read_length = [&](std::size_t& length) {
        if (length != 15) {
            return true;
        }
        for (;;) {
            if (in == packed.size() || length > plain_size) {
                return false;
            }
            const auto more = std::to_integer<std::size_t>(packed[in++]);
            length += more;
            if (more != 255) {
                return true;
            }
        }
    };
    for (;;) {
        if (in == packed.size()) {
            return false; // 組の始まりがない
        }
        const auto token = std::to_integer<std::size_t>(packed[in++]);
        std::size_t literals = token >> 4;
        if (!read_length(literals) || !fits(in, literals, packed.size()) ||
            !fits(out, literals, plain_size)) {
            return false;
        }
        in += literals;
        out += literals;
        if (in == packed.size()) {
            return out == plain_size;
        }
        if (!fits(in, 2, packed.size())) {
            return false;
        }
        const std::size_t offset = std::to_integer<std::size_t>(packed[in]) |
                                   std::to_integer<std::size_t>(packed[in + 1]) << 8;
        in += 2;
        std::size_t length = token & 15;
        if (offset == 0 || offset > out || !read_length(length) ||
            !fits(out, length + 4, plain_size)) {
            return false;
        }
        out += length + 4;
    }
}
```

長さに255が何億個も続く場合に備え、上限を超えた時点でやめています。

## 確かめ方：ファジング

検査に見落としがないかを、人の目だけで確かめるのは困難です。正しいアーカイブを少しずつ壊し、検査に通ったものを、隅々まで読んでみます。これを**ファジング（fuzzing）**と呼びます。

`code/appendix-g/archive_check_test.cpp`（抜粋）：

```cpp
HAKO_TEST("untrusted archive: random damage never escapes") {
    const std::vector<std::byte> good = sample_archive();
    hako::ArchiveHeader header;
    std::memcpy(&header, good.data(), sizeof(header));
    std::mt19937_64 random(53);
    int accepted = 0;
    for (int i = 0; i < 20'000; ++i) {
        std::vector<std::byte> bytes = good;
        for (std::size_t n = 1 + random() % 3; n > 0; --n) {
            // ヘッダーか、目次か、どこでも
            const std::size_t begin =
                random() % 3 == 0 ? static_cast<std::size_t>(header.toc_offset) : 0;
            const std::size_t end = begin == 0 && random() % 2 == 0 ? sizeof(header) : bytes.size();
            static constexpr unsigned interesting[] = {0, 1, 0x7F, 0x80, 0xFF};
            bytes[begin + random() % (end - begin)] =
                static_cast<std::byte>(random() % 2 == 0 ? interesting[random() % 5]
                                                         : static_cast<unsigned>(random() % 256));
        }
        seal_again(bytes);
        accepted += check_and_read(std::move(bytes));
    }
    CHECK(accepted > 0); // 意味の変わらない場所だけが変わったもの
    CHECK(accepted < 20'000);
}
```

`seal_again`は、書き換えた後に、CRCとハッシュを計算し直します。これがないと、ほとんどの入力が最初のCRCで断られ、その先を試せません。

AddressSanitizerを付けたビルドで動かします。範囲の外に触れば、その場で止まります。Windowsでは、`code/appendix-g`で次のように実行します。

```powershell
cmake -S . -B out -G "Visual Studio 18 2026" -A x64 -DHAKO_SANITIZE=address
```

```powershell
cmake --build out --config RelWithDebInfo --target archive-check-tests
```

```powershell
.\out\RelWithDebInfo\archive-check-tests.exe
```

```text
[ ok ] untrusted archive: a normal one is accepted
[ ok ] untrusted archive: a small file that expands too much
[ ok ] untrusted archive: changed names cannot leave the root
[ ok ] untrusted archive: random damage never escapes
[ ok ] untrusted LZ4: only accepts what the decoder can handle
5 run, 0 failed
```

この検査を外し、`ArchiveFs::mount`だけにすると、同じテストは異常終了しました。

Clangには、コードのどこを通ったかを見ながら入力を変えていく、**libFuzzer**が付いています。

`code/appendix-g/fuzz_archive.cpp`：

```cpp
// libFuzzerが、入力を少しずつ変えながら、何度も呼ぶ。
#include "read_everything.hpp"

#include "hako/archive_format.hpp"

#include <cstring>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto input = std::as_bytes(std::span(data, size));
    std::vector<std::byte> bytes(input.begin(), input.end());
    if (size >= sizeof(hako::ArchiveHeader)) { // CRCだけは合わせ、その先まで進めるようにする
        hako::ArchiveHeader header;
        std::memcpy(&header, bytes.data(), sizeof(header));
        header.file_size = size;
        hako::seal_header(header);
        std::memcpy(bytes.data(), &header, sizeof(header));
    }
    check_and_read(std::move(bytes));
    return 0;
}
```

```bash
cmake -S . -B out/fuzz -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo -DHAKO_SANITIZE=address,undefined -DHAKO_LIBFUZZER=ON
cmake --build out/fuzz --target fuzz-archive
mkdir corpus && cp 正しいアーカイブ corpus/
./out/fuzz/fuzz-archive -max_total_time=60 -max_len=65536 corpus
```

WSL2の上で60秒動かし、約116万回の入力で、問題は見つかりませんでした。「60秒では見つからなかった」というだけで、間違いがないことの証明ではありません。本当に配るなら、何時間も回します。

## だれが作ったかを確かめる：電子署名

ここまでの検査は、「安全に読めるか」を確かめるだけです。「自分たちが作ったものか」は分かりません。更新データが、配布の途中で、形式としては正しい別のものにすり替えられても、気づけません。

それを確かめるのが**電子署名（digital signature）**です。

1. 作った側は、自分だけが持つ**秘密鍵**で、データから署名を計算する
2. ゲームには、対になる**公開鍵**を入れておく
3. 受け取った側は、公開鍵で、データと署名の組が正しいかを確かめる

公開鍵からは、署名を作れません。ゲームを調べて公開鍵を取り出しても、偽物は作れないのです。

本書のアーカイブに付けるときの要点です。

- `toc_hash`に署名しても意味がない。MurmurHash3は、同じハッシュになる別のデータを、わざと作れるため。SHA-256やBLAKE2などの、**暗号学的ハッシュ**が要る
- マニフェストの形を変え、断片ごとの暗号学的ハッシュを並べる。その全体に署名する。受け取った断片から順に確かめられる
- 版の番号も、署名の対象に入れる。そうしないと、署名の正しい**古い版**を渡し、直したはずの問題を復活させられる
- 秘密鍵は、ビルド用の機械に置きっぱなしにしない

**署名の計算は、自分で書かないでください。** 正しく見えても、鍵が漏れる実装を作ってしまいやすい分野です。Ed25519という方式を使える、libsodiumのような実績のあるライブラリがあります。本書は外部ライブラリを使わない約束なので、コードは載せていません。

署名は、検査の代わりにはなりません。自分たちのツールの間違いで、壊れたデータに正しい署名が付くこともあります。

## セーブデータ

`check_save`（第48章）は、どんなに壊れたイメージでも安全に終わるように作りました。信用できないセーブ用イメージは、`SaveFs`でマウントする前に`check_save`で調べ、問題が1つでもあれば断ります。

それでも、次のことは残ります。

- **中身の値は、だれも調べていない。** 「持ち物の数」が40億でも、イメージとしては正しい。ゲームの側で、読んだ値の範囲を確かめる
- **遊ぶ人自身の改造は、防げない。** 手元のコンピューターにあるものは、いずれ書き換えられる。1人で遊ぶゲームなら、認めてしまうのも選択肢。順位を競うなら、大切な値はサーバーに置く

## 差分のパッチ

`apply_binary_patch`も、正しいパッチを前提にしています。更新では、**パッチを読む前に、署名を確かめる**のが基本です。署名を確かめる前のデータを、複雑な処理に渡さないでください。

modとして差分を受け取ることは、勧めません。検査する場所が増えます。できあがったアーカイブを受け取り、この付録の検査に通すほうが、ずっと簡単です。

## modに認めることを決める

- 変えてよいファイルを、決まったディレクトリの下に限る。`Vfs`では、そこだけに重ねる
- データだけを受け入れ、スクリプトやプログラムを動かすなら、別の備えを考える
- 画像や音を読むライブラリにも、同じ問題がある。検査に通った`.png`の中身までは、調べていない

## 確認の一覧

- [ ] 検査の前に、自分だけが書ける場所へ写したか
- [ ] メモリを確保する前に、大きさを確かめたか
- [ ] 足し算と掛け算の桁あふれを考えたか
- [ ] 名前を`VPath::parse`に通したか
- [ ] 展開後の大きさに、上限があるか
- [ ] 繰り返しは、必ず終わるか
- [ ] サニタイザーを付けて、ファジングをしたか
- [ ] 更新データの署名と、版の新しさを確かめたか

## 参考資料

- [LLVM：libFuzzer](https://llvm.org/docs/LibFuzzer.html)
- [RFC 8032：Edwards-Curve Digital Signature Algorithm (EdDSA)](https://www.rfc-editor.org/rfc/rfc8032)
- [libsodium documentation](https://doc.libsodium.org/)
