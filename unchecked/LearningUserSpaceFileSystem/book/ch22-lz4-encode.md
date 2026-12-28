# 第22章　LZ4ブロック形式の圧縮

## この章で作るもの

前章で、LZ4の展開ができるようになりました。この章では、展開できるデータを作る側、つまり圧縮を作ります。

目標は2つです。前章の`lz4_decompress`だけでなく、公式のライブラリliblz4でも展開できる、仕様どおりのデータを作ること。そして、本物に近いデータでどれだけ縮み、どれだけ速く戻せるかを確かめることです。

## 問題：一致を、どうやって見つけるか

展開は、指示書どおりに写すだけでした。圧縮する側は、その指示書を考えなければなりません。

「いまの位置から始まる内容と同じものが、前にあるか」を調べるとします。素直に、前のすべての位置と比べると、64 KiBのデータでは約20億回の比較になります。100 GBのゲームでは、とても終わりません。

圧縮のしかたは、仕様には書かれていません。決まっているのは、できあがるデータの形だけです。どう見つけるかは、作る側の自由です。

## 考え方：4バイトの並びを覚えておく

一致は4バイト以上と決まっています。それなら、4バイトの並びごとに「最後に見た位置」を覚えておけば、候補がすぐに見つかります。

```text
位置  0    5    10
      hako hako hako
```

1. 位置0で`hako`を見る。初めてなので、「`hako`は位置0」と覚えて進む
2. 位置5で、また`hako`を見る。覚えた位置0が候補になる
3. 位置0からと位置5からを比べ、同じである限り一致を延ばす
4. 「5バイト前から」という指示を書き、一致が終わった位置まで飛ぶ

覚える場所は、4バイトから計算した14ビットのハッシュで決めます。16,384個の枠があり、同じ枠に別の並びが来たら上書きします。古い位置を忘れるので、一致を見逃すことはあります。見逃しても、縮み方が少し悪くなるだけで、間違ったデータにはなりません。

この方法は、最初に見つかった一致をその場で使います。もう1バイト進めば、もっと長い一致があったかもしれません。それを調べない代わりに、速く終わります。目の前の最善を選び続けるやり方を、**貪欲法（greedy algorithm）**と呼びます。

### 終わり方の規則

仕様には、ブロックの終わりについての規則があります。

- 最後の5バイトは、必ずリテラルにする
- 最後の一致は、終わりの12バイト以上前から始める

展開する側が、前章で見たような「余分に書く」高速化をしても、範囲をはみ出しにくくするための約束です。13バイトより短いデータには、一致を使えません。

この規則を破っても、自分の展開器では元に戻せてしまいます。ほかの実装と組み合わせたときに初めて失敗する、見つけにくい間違いです。

## 実装

`code/ch22`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/lz4.hpp`、`src/lz4.cpp` | `lz4_compress`を追加 |
| `tests/lz4_test.cpp`、`tests/lz4_interop.py` | テストと、liblz4との突き合わせ |
| `examples/lz4_file.cpp` | ファイルを圧縮、展開する |
| `bench/content.hpp`、`bench/lz4_speed.cpp` | 測定用のデータと測定 |

`code/ch22/src/lz4.cpp`（抜粋）：

```cpp
std::vector<std::byte> lz4_compress(ByteSpan plain) {
    constexpr std::size_t min_match = 4;
    constexpr std::size_t last_literals = 5; // 末尾の5バイトは、必ずリテラルにする
    constexpr std::size_t match_margin = 12; // 一致は、末尾の12バイト以上前から始める
    constexpr std::size_t max_offset = 65535;
    constexpr int hash_bits = 14;

    std::vector<std::byte> out;
    out.reserve(plain.size() + plain.size() / 255 + 16);
    std::vector<std::uint32_t> last_seen(std::size_t{1} << hash_bits); // 位置+1。0は未使用
    const std::byte* const data = plain.data();
    std::size_t anchor = 0; // まだ書いていないリテラルの始まり
    std::size_t at = 0;
    while (plain.size() >= match_margin + 1 && at <= plain.size() - match_margin) {
        const std::uint32_t head = load32(data + at);
        std::uint32_t& slot = last_seen[(head * 2654435761u) >> (32 - hash_bits)];
        const std::size_t candidate = slot;
        slot = static_cast<std::uint32_t>(at + 1);
        // 違う4バイトが同じ枠に入ることもあるので、必ず中身を比べる
        if (candidate == 0 || at - (candidate - 1) > max_offset ||
            load32(data + candidate - 1) != head) {
            at += 1 + ((at - anchor) >> 6); // 見つからない所が続いたら、歩幅を広げる
            continue;
        }
        const std::size_t from = candidate - 1;
        std::size_t length = min_match;
        while (at + length < plain.size() - last_literals &&
               data[from + length] == data[at + length]) {
            ++length;
        }
        write_literals(out, plain.subspan(anchor, at - anchor), length - min_match);
        const std::size_t offset = at - from;
        out.push_back(static_cast<std::byte>(offset & 0xFF));
        out.push_back(static_cast<std::byte>(offset >> 8));
        write_length(out, length - min_match);
        at += length;
        anchor = at;
    }
    write_literals(out, plain.subspan(anchor), 0);
    return out;
}
```

`last_seen`には、位置に1を足した値を入れます。0を「まだ見ていない」の印にするためです。第18章の枠の表と同じやり方です。

`load32`で4バイトを比べるのを、省いてはいけません。違う4バイトが、同じ枠に入ることがあるからです。

`at += 1 + ((at - anchor) >> 6)`は、縮まないデータを早く切り上げる工夫です。一致が64バイト見つからなければ2バイトずつ、128バイトなら3バイトずつと、歩幅を広げます。圧縮済みの画像のようなデータで、時間を無駄にしません。

長さとリテラルを書く部分は、前章の読む処理の裏返しです。

`code/ch22/src/lz4.cpp`（抜粋）：

```cpp
void write_length(std::vector<std::byte>& out, std::size_t length) {
    if (length < 15) {
        return; // トークンに収まっている
    }
    for (length -= 15; length >= 255; length -= 255) {
        out.push_back(std::byte{255});
    }
    out.push_back(static_cast<std::byte>(length));
}
```

`code/ch22/src/lz4.cpp`（抜粋）：

```cpp
void write_literals(std::vector<std::byte>& out, ByteSpan literals, std::size_t match_code) {
    const std::size_t high = std::min<std::size_t>(literals.size(), 15);
    const std::size_t low = std::min<std::size_t>(match_code, 15);
    out.push_back(static_cast<std::byte>(high << 4 | low));
    write_length(out, literals.size());
    out.insert(out.end(), literals.begin(), literals.end());
}
```

## テスト

圧縮して展開すれば元に戻ることを、間違えやすい条件で確かめます。

`code/ch22/tests/lz4_test.cpp`（抜粋）：

```cpp
HAKO_TEST("lz4: round trips") {
    std::uint64_t state = 7;
    const auto next = [&] { return (state = state * 6364136223846793005 + 1) >> 40; };
    std::vector<std::byte> data;
    for (std::size_t size = 0; size < 400; ++size) { // 末尾の規則が効く、短い長さを全部
        for (const std::uint64_t kinds : {1u, 2u, 4u, 256u}) {
            data.resize(size);
            for (std::byte& b : data) {
                b = static_cast<std::byte>(next() % kinds);
            }
            check_round_trip(data);
        }
    }
    // 65,535バイトより遠い一致は使えない。同じ内容を、ちょうど境目の距離に置く
    for (const std::size_t distance : {65'534u, 65'535u, 65'536u, 65'537u}) {
        data.resize(distance + 100);
        for (std::byte& b : data) {
            b = static_cast<std::byte>(next());
        }
        std::ranges::copy(std::span(data).first(100),
                          data.begin() + static_cast<std::ptrdiff_t>(distance));
        check_round_trip(data);
    }
}
```

長さ0から399までを全部試すのは、終わり方の規則が短いデータで効くからです。値の種類が1、2、4、256のデータで、縮みやすいものと縮まないものを混ぜます。後半は、オフセットの上限である65,535の前後です。

```powershell
.\out\msvc\tests\Release\hako-tests.exe lz4:
```

```text
[ ok ] lz4: the example in the book
[ ok ] lz4: a block made by the reference implementation
[ ok ] lz4: small and empty blocks
[ ok ] lz4: random valid blocks
[ ok ] lz4: compresses the example to the same bytes as the reference implementation
[ ok ] lz4: round trips
[ ok ] lz4: size limits
7 run, 0 failed
```

### 別の実装と突き合わせる

自分で圧縮して自分で展開するテストでは、両方が同じ誤解をしていると見つけられません。そこで、liblz4と互いのデータを展開し合います。Ubuntuで、次のように実行しました。

`examples/lz4_file.cpp`は、ファイルを1個のブロックに圧縮、または展開するだけのプログラムです。

```bash
python3 tests/lz4_interop.py out/clang-asan/examples/RelWithDebInfo/lz4-file
```

```text
150 cases, 0 bad; text-like data: ours 1848213 bytes, liblz4 1846393 bytes
```

150件すべてが、両方向で一致しました。AddressSanitizerとUndefinedBehaviorSanitizerを有効にして実行しています。文字に近いデータの合計サイズは、liblz4の標準の圧縮と0.1%しか違いませんでした。

## どれだけ縮み、どれだけ速いか

3種類のデータを、それぞれ1 MiB用意しました。64 KiBずつ16個に分けて圧縮します。

- **table**：敵の一覧のような、文字で書いた表
- **mesh**：頂点の座標、向き、色を並べたもの
- **noise**：乱数。圧縮済みの画像や音声の代わり

```powershell
.\out\msvc\bench\Release\hako-bench.exe lz4-speed
```

| データ | 圧縮後の大きさ | 圧縮 | 展開 | 参考：WSL2、展開 |
|---|---:|---:|---:|---:|
| table | 34.7% | 0.69 GB/s | 4.1 GB/s | 4.2 GB/s |
| mesh | 51.1% | 0.43 GB/s | 5.3 GB/s | 6.7 GB/s |
| noise | 100.4% | 20.5 GB/s | 33.5 GB/s | 31.3 GB/s |

Core i9-12900Kの1個のスレッドでの値です。展開後のデータ量で数えた、15回の中央値です。

前章の冒頭で、毎秒2 GBのドライブなら、毎秒4 GBより速く展開できれば得をすると計算しました。tableは34.7%まで縮むので、条件はもう少し緩くなります。このパソコンの1個のスレッドなら、釣り合うあたりです。毎秒7 GBのドライブでは、1個のスレッドでは追いつきません。第37章で、複数のスレッドに分けます。

noiseは、0.4%大きくなりました。縮まないデータは、圧縮せずに入れるほうがよいことが分かります。次章で、チャンクごとに選べるようにします。

## 設計を振り返る

**もっとよく縮める探し方もあります。** 候補を1個だけでなく何個も覚え、最も長い一致を選びます。さらに、1バイト先から始めたほうが得かどうかも比べます。liblz4の高圧縮モードは、この方向の実装です。圧縮は何倍も遅くなりますが、**展開の速さは変わらないか、むしろ上がります**。指示の数が減るからです。ゲームでは、圧縮は開発中に1回、展開は遊ぶ人の数だけ行われます。出荷用のビルドだけ、時間をかけて圧縮する価値があります。

**辞書を使う方法もあります。** 小さなファイルは、繰り返しが現れる前に終わってしまい、縮みません。多くのファイルに共通する内容を、先頭に置いたことにして圧縮すると、小さなファイルもよく縮みます。小さな設定ファイルが何万個もあるなら検討に値します。ただし、辞書を変えると、すべてのファイルを作り直すことになります。

残っている制約です。

- 圧縮がアーカイブに組み込まれていない（第23章）
- 途中から展開できない（第23章）

## 演習

1. **確認**：同じバイトが100個続くデータを圧縮すると、どんなトークンの並びになりますか。最初のトークンのリテラルの長さと、一致のオフセットを答えてください。
2. **改造**：枠1個につき、最後に見た位置を2個覚え、長いほうの一致を選ぶように変えてください。圧縮後の大きさと時間が、どう変わるか測ってください。
3. **設計**：開発中のビルドと、出荷用のビルドで、圧縮のしかたを変えたいとします。`hako-pack`にどんな指定を加えますか。第17章の再現可能性は、どうなりますか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [LZ4 Block Format Description](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)（終わり方の規則）
