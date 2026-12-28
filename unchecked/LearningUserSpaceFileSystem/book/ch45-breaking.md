# 第45章　壊れ方を知る

## この章で作るもの

電源が落ちた後のイメージを、メモリの中で再現する`FaultInjectionDevice`を作ります。それを使って、前章の`SaveFs`をわざと壊し、何が起こるかを数えます。

`SaveFs`は、この章では直しません。どう壊れるかを知ってから、次の章で直します。

## 問題：電源断は、手で試せない

セーブの途中で電源が落ちても大丈夫か、どうすれば確かめられるでしょうか。

書いている最中にプログラムを終わらせる方法では、不十分です。プログラムが終わっても、OSに渡した書き込みは、後で保存先に届くからです。電源が落ちたときは、それが届きません。

実機の電源を抜くテストは、1回に何分もかかります。運よく壊れなかったのか、本当に大丈夫なのかも、区別できません。壊れたとしても、同じ状態をもう一度作れません。

ほしいのは、あらゆるタイミングを試せて、見つけた壊れ方を何度でも再現できる仕組みです。

## 考え方

### 書いた順には届かない

第12章で調べたとおり、`write`したデータは、まずOSやドライブのキャッシュに入ります。保存先に届く順番は、効率のよいように変わります。

`flush`が保証するのは、「`flush`が終わったとき、その前の書き込みは全部届いている」ことだけです。`flush`と`flush`の間の書き込みについては、何も分かりません。

```text
write A   write B   flush   write C   write D   write E   ← ここで電源断
└─────届いている─────┘      └── どれが届いたかは、分からない ──┘
```

電源が戻ったとき、C、D、Eの届き方は8通りあります。さらに、1つの書き込みの途中で切れて、前半だけが届くこともあります。

### 再現の決まり

電源が落ちた後の状態を、次の決まりで作ります。

- `flush`より前の書き込みは、全部届いている
- その後の書き込みは、512バイトごとに、届いたかどうかをばらばらに決める
- 同じ場所に2回書いたとき、古いほうが後から届くことはない

「ばらばらに」は、乱数で決めます。乱数の種（シード）が同じなら、結果も必ず同じになります。壊れたときのシードを記録しておけば、いつでも同じ壊れ方を再現できます。

512バイトは、多くのドライブが「途中で切れない」とする最小の単位です。それより小さい単位で切れる場合は、第47章で試します。

### 全部の位置で落とす

1つの操作は、数回の書き込みと`flush`でできています。1回目で落とす、2回目で落とす、と順にずらせば、操作の途中の全部の位置を試せます。それぞれの位置で、いくつものシードを試します。

残ったイメージを、次の5つに分けます。

| 状態 | 意味 | 判定 |
|---|---|---|
| old | 操作の前の状態 | よい |
| new | 操作の後の状態 | よい |
| unmountable | 開けない | 壊れた |
| wrong | 開けたが、どちらでもない内容 | 壊れた |
| breaks later | 正しく見えるが、次の書き込みで、ほかのファイルが壊れる | 壊れた |

操作の途中で落ちたのですから、oldでもnewでも構いません。**その中間が見えてはいけない**、というのが目標です。

最後の状態は、空き領域の記録だけが間違っている場合です。読むだけでは気づけないので、新しいファイルを1つ作ってみて、ほかのファイルが無事かを調べます。

## 実装

`code/ch45`は、前章の完成状態に次のファイルを加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/fault_injection_device.hpp`、`src/fault_injection_device.cpp` | 電源断を再現する保存先 |
| `tests/crash_points.hpp` | 全部の位置で落とし、結果を分類する |
| `examples/crash_demo.cpp` | 4つの操作で試し、数を表示する |
| `tests/fault_injection_test.cpp` | `FaultInjectionDevice`のテスト |

### 段階1：届いた内容と、読める内容を分ける

`code/ch45/include/hako/fault_injection_device.hpp`（抜粋）：

```cpp
// [単一]
class FaultInjectionDevice : public BlockDevice {
public:
    explicit FaultInjectionDevice(std::vector<std::byte> bytes)
        : durable_(bytes), current_(std::move(bytes)) {}

    // 今からcount回目の書き込みかflushで電源が落ち、それからは全部の関数が失敗する。1から数える
    void crash_after(std::uint64_t count) { crash_at_ = operations_ + count; }
    bool crashed() const { return operations_ >= crash_at_; }
    // これまでの、書き込みとflushの回数
    std::uint64_t operations() const { return operations_; }

    // 電源が戻ったときの内容を、1つ選んで作る。同じseedなら、必ず同じ内容になる。
    // 0は、flushした後の書き込みが全部失われた場合。1は、全部届いた場合。
    // 2からは、sectorバイトごとに、届いたかどうかをばらばらに決める
    std::vector<std::byte> after_power_loss(std::uint64_t seed, std::size_t sector = 512) const;

    Status read_at(std::uint64_t offset, MutableByteSpan dst) override;
    Status write_at(std::uint64_t offset, ByteSpan src) override;
    Status flush() override;
    std::uint64_t size() const override { return current_.size(); }
    Status resize(std::uint64_t size) override; // すぐに届くものとする
    DeviceCaps caps() const override { return {.durable_flush = true}; }

private:
    struct Write {
        std::uint64_t offset;
        std::vector<std::byte> bytes;
    };

    std::vector<std::byte> durable_; // 電源が落ちても残る
    std::vector<std::byte> current_; // 動いている間、読める内容
    std::vector<Write> pending_;     // 最後のflushの後の書き込み。頼まれた順
    std::uint64_t operations_ = 0;
    std::uint64_t crash_at_ = ~std::uint64_t{0};
};
```

動いている間は、書いた内容がすぐに読めます。電源が落ちて初めて、届いていなかったことが分かります。この違いを、`current_`と`durable_`で表します。

`code/ch45/src/fault_injection_device.cpp`（抜粋）：

```cpp
Status FaultInjectionDevice::write_at(std::uint64_t offset, ByteSpan src) {
    if (crashed()) {
        return fail(Error::io);
    }
    if (!fits(offset, src.size(), current_.size())) {
        return fail(Error::no_space);
    }
    ++operations_;
    pending_.push_back({offset, {src.begin(), src.end()}});
    std::ranges::copy(src, current_.begin() + static_cast<std::ptrdiff_t>(offset));
    if (crashed()) { // 電源が落ちたときの書き込みも、一部は届いているかもしれない
        return fail(Error::io);
    }
    return {};
}
```

`code/ch45/src/fault_injection_device.cpp`（抜粋）：

```cpp
Status FaultInjectionDevice::flush() {
    if (crashed()) {
        return fail(Error::io);
    }
    ++operations_;
    if (crashed()) {
        return fail(Error::io);
    }
    durable_ = current_;
    pending_.clear();
    return {};
}
```

### 段階2：電源が戻ったときの内容を作る

`code/ch45/src/fault_injection_device.cpp`（抜粋）：

```cpp
std::vector<std::byte> FaultInjectionDevice::after_power_loss(std::uint64_t seed,
                                                              std::size_t sector) const {
    std::mt19937_64 random(seed);
    const std::uint64_t chance = 1 + random() % 7; // 届く割合も、seedごとに変える
    std::vector<std::byte> bytes = durable_;
    // 同じ場所への書き込みは、古いほうが後から届くことはない。
    // そこで、場所ごとに「何回目の書き込みまで届いたか」を決める
    std::map<std::uint64_t, bool> stopped; // その場所には、もう届かない
    for (const Write& write : pending_) {
        for (std::size_t done = 0; done < write.bytes.size();) {
            const std::uint64_t at = write.offset + done;
            const std::size_t size =
                std::min(write.bytes.size() - done, sector - static_cast<std::size_t>(at % sector));
            bool& stop = stopped[at / sector];
            stop = stop || seed == 0 || (seed >= 2 && random() % 8 >= chance);
            if (!stop) {
                std::copy_n(write.bytes.begin() + static_cast<std::ptrdiff_t>(done), size,
                            bytes.begin() + static_cast<std::ptrdiff_t>(at));
            }
            done += size;
        }
    }
    return bytes;
}
```

書き込みを512バイトずつに分け、場所ごとに「どこまで届いたか」を決めます。いったん届かなくなった場所には、その後の書き込みも届きません。

シードの0と1は、特別な意味にしました。「全部失われた」と「全部届いた」は、乱数に任せず、必ず試したいからです。

### 段階3：全部の位置で試す

`code/ch45/tests/crash_points.hpp`（抜粋）：

```cpp
// imageに対してactionを行う。1つの位置につき、seeds通りの壊れ方を試す
inline CrashResults try_every_crash(const std::vector<std::byte>& image, SaveAction action,
                                    std::uint64_t seeds, std::size_t sector = 512) {
    const SaveContents before = contents_of(image).value();
    CrashResults results;
    SaveContents after;
    {
        const auto device = std::make_shared<hako::MemoryDevice>(image);
        const auto fs = hako::SaveFs::mount(device).value();
        if (!action(*fs)) {
            return results;
        }
        after = contents_of(fs).value();
    }
    for (std::uint64_t position = 1;; ++position) {
        const auto device = std::make_shared<hako::FaultInjectionDevice>(image);
        const auto fs = hako::SaveFs::mount(device).value();
        device->crash_after(position);
        const bool finished = action(*fs).has_value();
        for (std::uint64_t seed = 0; seed < seeds; ++seed) {
            classify(device->after_power_loss(seed, sector), before, after, results);
        }
        if (finished) { // 操作が終わった直後に、電源が落ちた場合まで試した
            return results;
        }
    }
}
```

操作が最後まで成功したら、その直後に電源が落ちた場合も調べて終わります。

## 壊してみる

ファイルの置き換え、作成、削除、名前の変更の4つを、位置ごとに200通りずつ試します。

```powershell
.\out\msvc\examples\Release\crash-demo.exe
```

```text
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1000 |  588 |  206 |           0 |   204 |            2
create    |   1400 |  999 |  202 |          93 |   106 |            0
remove    |   1000 |  240 |  420 |         176 |     0 |          164
rename    |   1400 |  782 |  272 |         172 |   174 |            0
```

どの操作でも、壊れたイメージができました。それぞれの原因を見てみましょう。

**wrong（replace）**：inodeの書き込みが届き、中身の書き込みが届かなかった場合です。inodeは新しい場所を指していますが、そこには前からあったゴミが入っています。

**unmountable（remove、rename）**：inode表が届いて、ディレクトリの項目が届かなかった場合などです。項目が、空のinodeを指しています。名前の変更では、新しい項目だけが届き、1つのinodeを2つの名前が指すこともあります。

**breaks later（remove）**：ビットマップだけが届いた場合です。ファイルはまだあるのに、そのブロックは空きと記録されています。次のファイルが同じ場所を使い、2つのファイルが壊れます。

どれも、**複数の場所を書き換えるのに、一部だけが届いた**ことが原因です。書く順番を工夫しても、`flush`を1回しか使わない限り、届く順番は決められません。1か所ずつ`flush`したとしても、その間で落ちれば中途半端な状態が残ります。

## テスト

`FaultInjectionDevice`そのものが間違っていたら、結果を信じられません。小さな例で、起こりうる状態が全部現れ、起こりえない状態が現れないことを確かめます。

`code/ch45/tests/fault_injection_test.cpp`（抜粋）：

```cpp
HAKO_TEST("fault injection: flushed writes survive, others may not") {
    FaultInjectionDevice device(std::vector<std::byte>(3 * 512));
    CHECK(device.write_at(0, filled('a')).has_value());
    CHECK(device.flush().has_value());
    CHECK(device.write_at(512, filled('b')).has_value());
    CHECK(device.write_at(1024, filled('c')).has_value());
    CHECK_EQ(letters(device.after_power_loss(0)), "a--");
    CHECK_EQ(letters(device.after_power_loss(1)), "abc");
    std::set<std::string> seen;
    for (std::uint64_t seed = 2; seed < 100; ++seed) {
        seen.insert(letters(device.after_power_loss(seed)));
        CHECK(device.after_power_loss(seed) == device.after_power_loss(seed)); // 再現できる
    }
    // cだけが届くこともある
    CHECK(seen == std::set<std::string>({"a--", "ab-", "a-c", "abc"}));
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe "fault injection:"
```

```text
[ ok ] fault injection: flushed writes survive, others may not
[ ok ] fault injection: writes to one place never arrive in reverse
[ ok ] fault injection: everything fails after the crash
3 run, 0 failed
```

## 設計を振り返る

**再現しているのは、決めたとおりの壊れ方だけです。** 書いていない場所が壊れる、`flush`が成功したのに届いていない、読むたびに違う内容が返る、といった故障は含みません。そうした故障をする保存先もあります。

**試していない組み合わせも残ります。** 1つの位置につき200通りなので、全部の組み合わせではありません。シードを増やせば、見つかる可能性が上がります。自動テストでは少なめにし、ときどき多く回すのがよいでしょう。

**プログラムの異常終了は、電源断より軽い故障です。** OSが動き続けていれば、渡し終えた書き込みは全部届きます。シード1が、これに当たります。電源断に耐えるなら、異常終了にも耐えます。

**この道具は、`SaveFs`以外にも使えます。** 第30章の切り替え記録は、`StoppingDevice`で試しました。あの道具は、止まった後の書き込みを失わせますが、順番の入れ替わりは再現しません。演習で試してください。

## 演習

1. **確認**：`write A`、`flush`、`write B`、`write C`の後で電源が落ちました。どれも512バイトで、場所は別々です。残りうる状態を全部書いてください。
2. **改造**：第30章の`install`を、`FaultInjectionDevice`の上で、全部の位置で落としてください。前の版か新しい版の、どちらかで必ず起動できますか。
3. **設計**：「`flush`が成功を返したのに、実は届いていない」保存先を再現するには、どこを変えますか。その保存先の上で、安全なセーブは作れるでしょうか。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [SQLite：How To Corrupt An SQLite Database File](https://www.sqlite.org/howtocorrupt.html)
