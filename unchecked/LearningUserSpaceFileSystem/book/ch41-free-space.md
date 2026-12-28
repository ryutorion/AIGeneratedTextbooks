# 第41章　空き領域の管理

## この章で作るもの

どのブロックが使われているかを記録し、空いているブロックを割り当てます。

- 1ブロックを1ビットで表す**ビットマップ（bitmap）**
- できるだけ続いた場所を選ぶ割り当て
- 変更をメモリにためておき、まとめて書く仕組み

## 問題：空いている場所が分からない

前章のイメージには、データを置く領域があります。しかし、その中のどこが使われているかは、どこにも書かれていません。

ゲームが動いている間だけなら、メモリ上の変数で覚えておけます。終了して、次に起動したときに困ります。全部のファイルをたどれば、使用中のブロックは分かります。ただし、そのためには「ファイルの場所」がすべて正しく読めなければなりません。

使用中かどうかを、イメージの中に記録しましょう。

## 考え方

### 1ブロックに1ビット

ブロック1個につき1ビットを使い、使用中なら1、空きなら0にします。

16 MiBのイメージは4,096ブロックなので、必要なのは512バイトです。1ブロックのビットマップで、32,768ブロック、128 MiBまでを表せます。

```text
ブロック番号   0  1  2  3  4  5  6  7   8  9 10 11 ...
ビット         1  1  1  1  1  1  1  1   1  1  1  0 ...
バイト         └──── 0xff ────┘   └─ 0x07 ...
```

ブロック`n`は、`n / 8`バイト目の、下から`n % 8`番目のビットです。

イメージの構造は、次のようになりました。スーパーブロックの`reserved`から2つを使い、ビットマップの場所を記録します。

```text
[スーパー][写し][ビットマップ][データ                    ]
```

スーパーブロックやビットマップ自身が置かれたブロックは、初めから使用中にしておきます。割り当ての処理が、特別扱いをしなくて済みます。

### 続いた場所を選ぶ

5個のブロックが要るとき、離れた5か所より、続いた5個のほうがよい場所です。1回の要求で読み書きでき、場所の記録も1つで済みます。連続したブロックの範囲を、`Extent`という構造体で表します。

割り当ては、次の順に選びます。

1. 前から探し、必要な数だけ続いた空きがあれば、そこを使う
2. なければ、いちばん長く続いた空きを使う。足りない分は、もう一度頼む

### 変更は、メモリにためる

ブロックを1個割り当てるたびに、ビットマップのブロックを書くのは無駄です。それだけでなく、この後の章で作る「全部か、無か」の更新のために、変更したブロックを覚えておく必要があります。

- `cached_`：保存先と同じ内容の写し
- `changed_`：変更した、まだ書いていないブロック

読むときは`changed_`を先に見ます。`write_back`で保存先に書き、`discard`で捨てます。

## 実装

`code/ch41`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/save_format.hpp` | `Extent`と、ビットマップの位置 |
| `include/hako/save_volume.hpp`、`src/save_volume.cpp` | 割り当て、解放、変更の管理 |
| `examples/save_demo.cpp` | ビットマップの変化を表示する |

### 段階1：変更をためる

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Result<ByteSpan> SaveVolume::view(std::uint32_t block) {
    if (const auto it = changed_.find(block); it != changed_.end()) {
        return it->second;
    }
    auto it = cached_.find(block);
    if (it == cached_.end()) {
        Block bytes(save_block);
        HAKO_TRY(device_->read_at(position_of(block), bytes));
        it = cached_.emplace(block, std::move(bytes)).first;
    }
    return it->second;
}
```

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Result<MutableByteSpan> SaveVolume::edit(std::uint32_t block) {
    const auto current = view(block);
    HAKO_TRY(current);
    auto [it, added] = changed_.try_emplace(block);
    if (added) {
        it->second.assign(current->begin(), current->end());
    }
    return it->second;
}
```

`try_emplace`は、キーがなければ空の値を加え、あれば何もしません。2回目からの`edit`は、変更後のブロックをそのまま返します。

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::write_back() {
    for (const auto& [block, bytes] : changed_) {
        HAKO_TRY(device_->write_at(position_of(block), bytes));
    }
    HAKO_TRY(device_->flush());
    for (auto& [block, bytes] : changed_) {
        cached_[block] = std::move(bytes);
    }
    changed_.clear();
    return {};
}
```

### 段階2：空きを探す

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::for_each_free(FunctionRef<bool(Extent)> visit) {
    Extent run{};
    ByteSpan bits;
    for (std::uint32_t block = super_.data_start; block < super_.block_count; ++block) {
        if (bits.empty() || block % bits_per_block == 0) {
            const auto next = view(super_.bitmap_start + block / bits_per_block);
            HAKO_TRY(next);
            bits = *next;
        }
        const std::uint32_t bit = block % bits_per_block;
        if ((bits[bit / 8] & bit_of(bit)) == std::byte{0}) {
            if (run.count == 0) {
                run.start = block;
            }
            ++run.count;
        } else if (run.count > 0) {
            if (!visit(run)) {
                return {};
            }
            run = {};
        }
    }
    if (run.count > 0) {
        visit(run);
    }
    return {};
}
```

空きが続く範囲を1つずつ渡す関数を作っておくと、割り当ても、空き容量の計算も、短く書けます。

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Result<Extent> SaveVolume::allocate(std::uint32_t count) {
    assert(count > 0);
    Extent best{};
    HAKO_TRY(for_each_free([&](Extent run) {
        if (run.count > best.count) {
            best = {run.start, std::min(run.count, count)};
        }
        return best.count < count;
    }));
    if (best.count == 0) {
        return fail(Error::no_space);
    }
    HAKO_TRY(mark(best, true));
    return best;
}
```

### 段階3：印を付ける

`code/ch41/src/save_volume.cpp`（抜粋）：

```cpp
Status SaveVolume::mark(Extent extent, bool used) {
    for (std::uint32_t block = extent.start; block < extent.start + extent.count; ++block) {
        const auto bits = edit(super_.bitmap_start + block / bits_per_block);
        HAKO_TRY(bits);
        std::byte& eight = (*bits)[block % bits_per_block / 8];
        assert(((eight & bit_of(block)) != std::byte{0}) != used); // 二重の割り当てか、二重の解放
        eight = used ? eight | bit_of(block) : eight & ~bit_of(block);
    }
    return {};
}
```

使用中のブロックを割り当てたり、空きのブロックを解放したりするのは、プログラムの間違いです。2つのファイルが同じブロックを使うと、片方への書き込みが、もう片方を壊します。`assert`で、すぐに見つけます。

### 段階4：変化を見る

```powershell
.\out\msvc\examples\Release\save-demo.exe
```

```text
empty
00000000  07 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
a: 5 blocks from 3, b: 3 blocks from 8
allocated a and b
00000000  ff 07 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
released a
00000000  07 07 00 00 00 00 00 00 00 00 00 00 00 00 00 00  ................
```

初めは3ブロックが使用中なので、`07`（2進数で`00000111`）です。5個と3個を割り当てると、11ブロック分の`ff 07`になります。最初の5個を解放すると、間に空きができ、`07 07`になりました。

## テスト

`code/ch41/tests/save_volume_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save volume: allocate, release and allocate again") {
    const auto device = std::make_shared<MemoryDevice>();
    CHECK(SaveVolume::format(*device, {.block_count = 13}).has_value()); // 使えるのは3から12まで
    auto volume = SaveVolume::mount(device).value();
    CHECK_EQ(volume.free_blocks().value(), 10u);
    CHECK_EQ(volume.allocate(3).value(), (Extent{3, 3}));
    CHECK_EQ(volume.allocate(2).value(), (Extent{6, 2}));
    CHECK_EQ(volume.allocate(1).value(), (Extent{8, 1}));
    CHECK(volume.release({6, 2}).has_value());
    // 空きは6から7と、9から12。3個続いた場所を選ぶ
    CHECK_EQ(volume.allocate(3).value(), (Extent{9, 3}));
    // 3個続いた場所がないので、いちばん長いところを返す
    CHECK_EQ(volume.allocate(3).value(), (Extent{6, 2}));
    CHECK_EQ(volume.allocate(3).value(), (Extent{12, 1}));
    CHECK(volume.allocate(1).error() == Error::no_space);
}
```

ビットマップが2ブロック以上になる場合は、境界をまたぐ割り当てを確かめます。

`code/ch41/tests/save_volume_test.cpp`（抜粋）：

```cpp
HAKO_TEST("save volume: a bitmap of more than one block") {
    const auto device = std::make_shared<MemoryDevice>();
    CHECK(SaveVolume::format(*device, {.block_count = 40'000}).has_value());
    auto volume = SaveVolume::mount(device).value();
    CHECK_EQ(volume.super().data_start, 4u);
    CHECK_EQ(volume.allocate(32'760).value(), (Extent{4, 32'760}));
    CHECK_EQ(volume.allocate(10).value(), (Extent{32'764, 10})); // 2つのブロックにまたがる
    CHECK(volume.write_back().has_value());
    CHECK_EQ(SaveVolume::mount(device).value().free_blocks().value(), 40'000u - 32'774);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "save volume:"
```

```text
[ ok ] save volume: format, then mount
[ ok ] save volume: one damaged superblock is survivable
[ ok ] save volume: an interrupted format leaves the old image, the new one, or none
[ ok ] save volume: reject what is not a save image
[ ok ] save volume: allocate, release and allocate again
[ ok ] save volume: changes stay in memory until written back
[ ok ] save volume: a bitmap of more than one block
7 run, 0 failed
```

## 設計を振り返る

**割り当てるたびに、前から探します。** 4,096ブロックなら、512バイトを見るだけです。数百GBのドライブを扱うファイルシステムでは、この方法は遅すぎます。空きの場所と長さを木にまとめて持つなどの工夫をしています。

**空き領域を、つないだ一覧で持つ方法もあります。** 空いているブロックの中に、次の空きブロックの番号を書いておく方法です。ビットマップの場所が要らなくなりますが、続いた場所を探すのが難しくなります。一覧が途中で切れると、その先の空きが全部分からなくなる弱点もあります。

**断片化は、起こり続けます。** 作って消してを繰り返すと、空きが細切れになります。セーブデータでは、ファイルの数も大きさも限られるので、詰め直す処理は作りません。イメージを、必要な量の2倍以上にしておけば、困ることはほとんどないでしょう。

**ビットマップは、作り直せる情報です。** 全部のファイルの場所が正しければ、そこから計算できます。第48章の検査ツールは、この性質を使って、間違いを見つけます。

## 演習

1. **確認**：使用中のブロックが、0〜9、12、20〜31の32ブロックのイメージがあります。ビットマップの4バイトを、16進数で書いてください。4個を割り当てると、どこになりますか。
2. **改造**：前から探す代わりに、必要な数にいちばん近い長さの空きを選ぶようにしてください。断片化のしかたは、どう変わりますか。
3. **設計**：ビットマップを、割り当てのたびではなく、終了のときだけ書くことにしました。異常終了したら、何が起こりますか。次の起動で、どう直せますか。

解答例は[付録E](appendix-e.md)にあります。
