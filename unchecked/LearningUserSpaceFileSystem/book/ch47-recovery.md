# 第47章　リカバリー

## この章で作るもの

マウントのときにジャーナルを適用する処理を、**リカバリー（recovery）**と呼びます。前章で最初の形を作りました。この章では、それが本当に信頼できるかを、もっと意地悪な条件で確かめます。

- リカバリーの途中で、もう一度電源が落ちる
- 操作と電源断を、何度も繰り返す
- 必要な`flush`を1つ抜いたら、テストが気づくかどうか

そのうえで、健康なイメージを開くだけなら、何も書かないようにします。

## 問題：直している途中で、また落ちたら

停電の後、電源が戻って、ゲームを起動したとします。リカバリーが、ジャーナルの1つ目のブロックを書き終え、2つ目を書いている途中で、もう一度停電しました。

最初の停電の後と、同じイメージではありません。1つ目のブロックは新しく、2つ目は途中まで書かれています。もう一度起動したとき、正しく直せるでしょうか。

停電が続けて起こるのは、珍しいことではありません。電池の切れかけた携帯機では、起動するたびに落ちることもあります。

もう1つ、小さな問題があります。前章の`recover`は、ジャーナルがそろっていれば、毎回書き直して`flush`します。最後の確定がきちんと終わっていても、起動のたびに書き込みが起こります。

## 考え方

### 何度行っても、同じ結果になる

リカバリーが行うのは、「66番のブロックを、この内容にする」という書き込みです。すでにその内容になっている場所に、もう一度書いても、何も変わりません。

このように、1回行っても、何度行っても結果が同じになる性質を、**冪等（idempotent）**と呼びます。

ジャーナルの中身が「66番のブロックの、3番目のビットを反転する」だったら、こうはいきません。2回行うと、元に戻ってしまいます。変更のしかたではなく、変更後の内容を丸ごと記録したのは、このためです。

リカバリーの間、ジャーナル自体は書き換えません。途中で落ちても、次の起動で、同じジャーナルから最初からやり直せます。

### リカバリーに、flushは要らない

適用した内容が保存先に届く前に、電源が落ちたとします。ジャーナルは残っているので、次の起動でまた適用されます。問題ありません。

困るのは、適用した内容が届かないまま、**ジャーナルが上書きされた**場合だけです。ジャーナルを上書きするのは次の確定で、その手順の1番目が`flush`でした。ここで、リカバリーが書いた内容も届きます。

### 違うところだけ書く

本来の場所を読み、ジャーナルの内容と同じなら、書くのをやめます。前回の確定がきちんと終わっていれば、書き込みは1回も起こりません。

## 実装

`code/ch47`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `src/save_volume.cpp` | 違うところだけを書くリカバリー |
| `include/hako/fault_injection_device.hpp` | 働かない`flush`を再現する`ignore_flush` |
| `tests/crash_points.hpp`、`tests/crash_test.cpp` | より厳しいテスト |
| `examples/crash_demo.cpp` | `flush`を抜いた場合の結果も表示する |

`recover`の最後の部分を、次のように変えます。

`code/ch47/src/save_volume.cpp`（抜粋）：

```cpp
    for (std::size_t i = 0; i < header.block_count; ++i) {
        const std::uint32_t target = header.targets[i];
        const auto bytes = contents.subspan(i * save_block, save_block);
        const auto current = view(target);
        HAKO_TRY(current);
        if (!std::ranges::equal(*current, bytes)) {
            HAKO_TRY(device_->write_at(position_of(target), bytes));
            cached_.erase(target);
        }
    }
    // flushはいらない。次の確定の手順1より前に電源が落ちても、同じジャーナルがまだ残っている
    sequence_ = header.sequence;
    return {};
```

## テスト

### リカバリーの途中で落とす

1回目の電源断の後、イメージは「操作の前」か「操作の後」のどちらかに決まります。その後は、何度落ちても、決まった状態が変わってはいけません。

`code/ch47/tests/crash_test.cpp`（抜粋）：

```cpp
HAKO_TEST("crash: recovery itself can be interrupted, again and again") {
    const auto image = image_before_crash();
    int interrupted = 0;
    for (const CrashCase& c : crash_cases) {
        for (std::uint64_t position = 1; position <= 8; ++position) {
            const auto device = std::make_shared<hako::FaultInjectionDevice>(image);
            const auto fs = hako::SaveFs::mount(device).value();
            device->crash_after(position);
            const bool finished = c.action(*fs).has_value();
            for (std::uint64_t seed = 0; seed < 20; ++seed) {
                // 1回目の電源断で、前か後かは決まる。後は何度落ちても、変わってはいけない
                std::vector<std::byte> damaged = device->after_power_loss(seed);
                const auto expected = contents_of(damaged);
                CHECK(expected.has_value());
                for (std::uint64_t again = 1; again <= 4; ++again) {
                    const auto second = std::make_shared<hako::FaultInjectionDevice>(damaged);
                    second->crash_after(again);
                    const bool mounted = hako::SaveFs::mount(second).has_value();
                    interrupted += !mounted;
                    damaged = second->after_power_loss(seed + again);
                    CHECK(contents_of(damaged) == expected);
                }
            }
            if (finished) {
                break;
            }
        }
    }
    CHECK(interrupted > 100); // リカバリーの途中で、本当に落ちている
}
```

最後の`CHECK`は、リカバリーの途中で本当に落ちていることの確認です。書き込みが1回も起こらなければ、このテストは何も試していないことになります。

### でたらめに続ける

決まった操作だけでは、思いつかなかった組み合わせを見落とします。乱数で操作を選び、乱数で決めた時に電源を落とし、残ったイメージから、また続けます。

`code/ch47/tests/crash_test.cpp`（抜粋）：

```cpp
// でたらめな操作を続け、でたらめな時に電源を落とし、残ったイメージから続ける
HAKO_TEST("crash: random operations with random power losses") {
    for (std::uint64_t seed = 0; seed < 30; ++seed) {
        std::mt19937_64 random(seed);
        std::vector<std::byte> image = image_before_crash();
        SaveContents confirmed = contents_of(image).value(); // 成功が返った変更は、全部残る
        for (int life = 0; life < 10; ++life) {
            const auto device = std::make_shared<hako::FaultInjectionDevice>(image);
            const auto fs = hako::SaveFs::mount(device).value();
            device->crash_after(1 + random() % 40);
            SaveContents attempted = confirmed; // 電源が落ちたときの操作は、どちらでもよい
            while (!device->crashed()) {
                attempted = confirmed;
                const std::string name = std::format("d{}/f{}", random() % 2, random() % 4);
                const std::string other = std::format("d{}/f{}", random() % 2, random() % 4);
                hako::Status status;
                if (random() % 3 != 0) {
                    const std::string text(random() % 20'000,
                                           static_cast<char>('a' + random() % 26));
                    status = fs->write_file(path(name), text_bytes(text));
                    attempted[name] = text;
                } else if (!confirmed.contains(name)) {
                    continue;
                } else if (random() % 2 == 0) {
                    status = fs->remove(path(name));
                    attempted.erase(name);
                } else {
                    status = fs->rename(path(name), path(other));
                    const std::string text = attempted.extract(name).mapped();
                    attempted[other] = text;
                }
                if (status) {
                    confirmed = attempted;
                } else {
                    CHECK(status.error() == hako::Error::io);
                }
            }
            image = device->after_power_loss(random());
            const auto found = contents_of(image);
            CHECK(found == confirmed || found == attempted);
            if (!found) {
                break;
            }
            confirmed = *found;
        }
    }
}
```

確かめるのは、次の2つです。

- `write_file`などが成功を返した変更は、必ず残っている（`confirmed`）
- 電源が落ちたときに行っていた操作は、行われたか、行われなかったかの、どちらか（`attempted`）

### テストをテストする

全部が成功しているとき、「正しいから成功した」のか、「テストが何も見ていないから成功した」のかは、区別できません。そこで、必要な`flush`を1つ抜き、テストが失敗することを確かめます。

`ignore_flush`は、成功を返すのに、実は何も届けない`flush`を再現します。

```powershell
.\out\msvc\examples\Release\crash-demo.exe
```

```text
every flush works
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1400 |  698 |  702 |           0 |     0 |            0
create    |   1800 |  746 | 1054 |           0 |     0 |            0
remove    |   1400 |  530 |  870 |           0 |     0 |            0
rename    |   1800 |  556 | 1244 |           0 |     0 |            0

the first flush does nothing
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1400 |  712 |  606 |           0 |    82 |            0
create    |   1800 |  752 | 1004 |           0 |    44 |            0
remove    |   1400 |  530 |  870 |           0 |     0 |            0
rename    |   1800 |  556 | 1244 |           0 |     0 |            0

the second flush does nothing
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1400 | 1025 |  315 |           0 |     0 |           60
create    |   1800 | 1464 |  247 |          63 |     0 |           26
remove    |   1400 |  828 |  352 |         102 |     0 |          118
rename    |   1800 | 1297 |  228 |         126 |   149 |            0
```

1回目の`flush`がないと、新しい中身が届く前に、ジャーナルが届くことがあります。inodeは新しい場所を指しているのに、中身がありません。中身を書かない`remove`と`rename`は、この1回の操作だけなら壊れません。

2回目の`flush`がないと、ジャーナルが届く前に、本来の場所が書き換わることがあります。前章の、ジャーナルのない状態と同じ壊れ方です。

`code/ch47/tests/crash_test.cpp`（抜粋）：

```cpp
// テストのテスト。必要なflushがなくなったら、必ず気づけるか
HAKO_TEST("crash: the tests notice when either flush is missing") {
    const auto image = image_before_crash();
    for (const std::uint64_t ignored : {1, 2}) {
        int broken = 0;
        for (const CrashCase& c : crash_cases) {
            broken += try_every_crash(image, c.action, {.ignored_flush = ignored}).broken();
        }
        CHECK(broken > 0);
    }
}
```

### 実行する

```powershell
.\out\msvc\tests\Release\hako-tests.exe crash:
```

```text
[ ok ] crash: every position leaves the old state or the new one
[ ok ] crash: the tests notice when either flush is missing
[ ok ] crash: recovery itself can be interrupted, again and again
[ ok ] crash: mounting a healthy image writes nothing
[ ok ] crash: random operations with random power losses
[ ok ] crash: after a failed commit, writing stops until the next mount
6 run, 0 failed
```

最初のテストでは、書き込みが64バイト単位で切れる場合も試しています。ドライブが約束する512バイトより、さらに細かい壊れ方です。ジャーナルはCRCで守られ、本来の場所はジャーナルから直せるので、それでも壊れません。

## 設計を振り返る

**確定が`io`で失敗した後の動きも、決まっています。** 最後のテストは、ジャーナルを書いた後の失敗を再現しています。`write_file`は失敗を返しますが、マウントし直すと、新しい内容になっていました。失敗を「書かれていない」と決めつけて、画面に「前のデータが残っています」と表示してはいけません。

**`flush`が嘘をつく保存先には、勝てません。** `ignore_flush`の結果が示すとおり、`flush`の約束が守られなければ、どんなに工夫しても壊れます。安いUSBメモリや、設定を変えたドライブで起こることがあります。

**何通り試せば十分か、という答えはありません。** このテストは、1秒ほどで終わる数にしてあります。大きな変更をしたときは、シードの数を増やして、長く回してください。失敗したら、そのシードを、ふだんのテストに加えます。

**ジャーナルは1回分しか残りません。** 最後の確定より前の状態には、戻れません。間違って上書きしたセーブを元に戻す機能は、第49章で、別の仕組みとして作ります。

## 演習

1. **確認**：ジャーナルに、ブロック66、67、80の3個が入っています。66だけが届いた状態で起動し、67を書いたところで、また落ちました。次の起動で、`recover`は何個のブロックを書きますか。67の書き込みは、届いていたとします。
2. **改造**：でたらめなテストに、シードを引数で受け取って長く回すプログラムを加えてください。失敗したら、シードと、何回目の電源断だったかを表示します。
3. **設計**：リカバリーに時間がかかるようになったとします。適用が終わる前に、ゲームを始められますか。始めるなら、何に気をつけますか。

解答例は[付録E](appendix-e.md)にあります。
