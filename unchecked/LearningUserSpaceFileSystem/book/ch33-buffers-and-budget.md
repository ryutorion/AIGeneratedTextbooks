# 第33章　読み込み先のメモリと予算

## この章で作るもの

読み込み先のメモリを貸し出す`BufferPool`を作ります。

- 返されたメモリを、次の読み込みで使い回す
- 使うメモリの合計に、上限を付ける
- 上限を超えそうなら、確保せずに`over_budget`を返す

次章から、読み込みは別のスレッドで進みます。その前に、「読み込み先のメモリを誰が持ち、いつまで生かすか」を決めておきます。

## 問題：確保するだけで、時間がかかる

ファイル全体を読むために`std::vector<std::byte>`を作ると、2つの費用がかかります。

1つは、要素を0で埋める時間です。すぐに読み込みで上書きするので、無駄になります。もう1つは、大きなメモリをOSからもらう時間です。OSは、新しいページに最初に触ったときに、中身を0にしたページを用意します。

用意して、4 KiBごとに1バイト書き、解放するまでの時間を測りました。

```powershell
.\out\msvc\bench\Release\hako-bench.exe buffer-cost
```

| 用意のしかた | 64 KiB | 1 MiB | 8 MiB |
|---|---:|---:|---:|
| `std::vector` | 0.96 | 220 | 1,609 |
| 0で埋めない確保 | 0.11 | 142 | 1,000 |
| `BufferPool`（この章で作るもの） | 0.04 | 0.58 | 5.42 |

この環境のWindowsでの中央値です。単位はマイクロ秒です。1 MiBを`std::vector`で用意すると、約0.2ミリ秒かかります。前章の測定では、256 KiBのファイルを読んで展開する時間が約0.11ミリ秒でした。それに比べて、無視できない長さです。0で埋めないようにしても、OSからもらう時間が残ります。使い回せば、両方がなくなります。

時間のほかに、もう1つ問題があります。地図を切り替える瞬間に、新しい地図の全部の素材を同時に読み始めたら、古い地図の分と合わせて、メモリが足りなくなるかもしれません。確保に失敗してから気づくのでは、遅すぎます。

## 考え方

### 誰が持つか

別のスレッドで読んでいる間、読み込み先のメモリは生きていなければなりません。決め方は3つあります。

| 持ち主 | 長所 | 短所 |
|---|---|---|
| 呼び出し側が、終わるまで保つ | 好きな場所に直接読める | 先に破棄すると、壊れたメモリに書き込まれる |
| ライブラリが確保し、結果として渡す | 寿命を間違えない | 描画用のメモリなどへ、もう1回写すことになる |
| 共有ポインターで両方が持つ | 安全 | 解放される時が読みにくい |

読み込みの基本の関数は、1番目のままにします。その上に、2番目の使い方を組み立てられる部品として、`BufferPool`を用意します。

### 大きさをそろえる

返ってきた5,000バイトのメモリは、6,000バイトの要求には使えません。大きさがばらばらだと、使い回せる機会が減ります。

そこで、4 KiB以上の2の累乗に切り上げます。5,000バイトも6,000バイトも、8 KiBになります。最悪の場合、ほぼ半分が無駄になりますが、使い回しの判断は単純になります。

### 予算の数え方

予算には、貸しているメモリだけでなく、返ってきて待っているメモリも含めます。どちらも、OSから見れば使用中だからです。

新しく確保すると予算を超える場合は、待っているメモリを先に手放します。貸しているものだけで予算を超えるなら、失敗させます。

```text
予算 64 KiB
  貸出中 32 KiB × 1、待機中 32 KiB × 1
  → 4 KiBの要求：待機中の32 KiBをOSに返してから、4 KiBを確保する
  → 64 KiBの要求：貸出中があるので、over_budget
```

失敗したときに待つか、小さい素材で済ませるか、ほかのものを解放するかは、ゲームが決めることです。

## 実装

`code/ch33`は、前章の完成状態に次の変更を加えたものです。

| ファイル | 内容 |
|---|---|
| `include/hako/buffer_pool.hpp`、`src/buffer_pool.cpp` | `Buffer`と`BufferPool` |
| `include/hako/load.hpp`、`src/load.cpp` | ファイル全体を借りたメモリに読む |
| `include/hako/error.hpp` | `over_budget`を追加 |
| `tests/buffer_pool_test.cpp`、`bench/buffer_cost.*` | テストと測定 |

### 段階1：借りている間だけ使えるメモリ

`code/ch33/include/hako/buffer_pool.hpp`（抜粋）：

```cpp
class Buffer {
public:
    Buffer() = default;
    Buffer(Buffer&& other) noexcept { swap(other); }
    Buffer& operator=(Buffer&& other) noexcept {
        Buffer(std::move(other)).swap(*this);
        return *this;
    }
    ~Buffer();

    MutableByteSpan bytes() const { return {memory_.get(), size_}; }

private:
    friend class BufferPool;
    void swap(Buffer& other) noexcept {
        std::swap(pool_, other.pool_);
        std::swap(memory_, other.memory_);
        std::swap(size_, other.size_);
        std::swap(size_class_, other.size_class_);
    }

    BufferPool* pool_ = nullptr;
    std::unique_ptr<std::byte[]> memory_;
    std::size_t size_ = 0;
    std::size_t size_class_ = 0;
};
```

`Buffer`は移動だけができ、コピーはできません。破棄すると、デストラクターがプールに返します。

### 段階2：貸す

`code/ch33/src/buffer_pool.cpp`（抜粋）：

```cpp
Result<Buffer> BufferPool::acquire(std::size_t size) {
    const std::size_t size_class =
        std::max<std::size_t>(min_class, std::bit_width(size - (size > 0)));
    if (size_class >= idle_.size()) {
        return fail(Error::over_budget);
    }
    const std::size_t capacity = std::size_t{1} << size_class;
    Buffer buffer;
    if (auto& same = idle_[size_class]; !same.empty()) {
        buffer.memory_ = std::move(same.back());
        same.pop_back();
    } else {
        if (capacity > budget_ - lent_) {
            return fail(Error::over_budget);
        }
        // 別の大きさで待っているメモリを、大きいほうから手放して場所を空ける
        for (std::size_t i = idle_.size(); i-- > 0 && used_ + capacity > budget_;) {
            while (!idle_[i].empty() && used_ + capacity > budget_) {
                idle_[i].pop_back();
                used_ -= std::size_t{1} << i;
            }
        }
        buffer.memory_ = std::make_unique_for_overwrite<std::byte[]>(capacity); // 0で埋めない
        used_ += capacity;
    }
    lent_ += capacity;
    peak_ = std::max(peak_, lent_);
    buffer.pool_ = this;
    buffer.size_ = size;
    buffer.size_class_ = size_class;
    return buffer;
}
```

`std::make_unique_for_overwrite`は、中身を0で埋めずに確保する関数です。第15章で先送りした、0で埋めるのを避ける方法がこれです。

中身は、読み込みが終わるまで決まっていません。読んではいけない場所なので、`load_file`のように、読み終えてから渡す関数で包みます。

### 段階3：ファイル全体を読む

`code/ch33/src/load.cpp`（抜粋）：

```cpp
Result<Buffer> load_file(Vfs& vfs, PathRef path, BufferPool& pool) {
    const auto info = vfs.stat(path);
    HAKO_TRY(info);
    auto buffer = pool.acquire(static_cast<std::size_t>(info->size));
    HAKO_TRY(buffer);
    const auto file = vfs.open(path);
    HAKO_TRY(file);
    const auto count = vfs.read(*file, 0, buffer->bytes());
    HAKO_TRY(vfs.close(*file));
    HAKO_TRY(count);
    if (*count != info->size) {
        return fail(Error::end_of_file); // statの後で、ファイルが短くなった
    }
    return buffer;
}
```

## テスト

`code/ch33/tests/buffer_pool_test.cpp`（抜粋）：

```cpp
HAKO_TEST("buffer pool: the budget is never exceeded") {
    BufferPool pool(64 * 1024);
    Buffer a = pool.acquire(32 * 1024).value();
    Buffer b = pool.acquire(32 * 1024).value();
    CHECK(pool.acquire(1).error() == Error::over_budget);
    b = Buffer(); // 返す
    std::vector<Buffer> small;
    for (int i = 0; i < 8; ++i) { // 待っている32 KiBを手放して、4 KiBを8個作る
        small.push_back(pool.acquire(4096).value());
    }
    CHECK(pool.acquire(1).error() == Error::over_budget);
    CHECK_EQ(pool.used(), 64u * 1024);
    small.clear();
    a = Buffer();
    CHECK(pool.acquire(64 * 1024).has_value());
    CHECK(pool.acquire(64 * 1024 + 1).error() == Error::over_budget);
    CHECK(pool.acquire(~std::size_t{0}).error() == Error::over_budget);
    CHECK_EQ(pool.peak(), 64u * 1024);
}
```

```powershell
.\out\msvc\tests\Release\hako-tests.exe buffer
```

```text
[ ok ] buffer pool: memory is reused
[ ok ] buffer pool: the budget is never exceeded
[ ok ] buffer pool: moving a buffer returns it exactly once
[ ok ] load: a whole file into a pooled buffer
4 run, 0 failed
```

`buffer`という名前を含むテストだけを実行しています。`load_file`のテストは、`load:`で始まります。

## 設計を振り返る

**2の累乗への切り上げは、無駄が大きすぎることもあります。** 33 MiBの素材に64 MiBを使うのは困ります。2倍の間を4段階に分ければ、無駄は最大でも約20%になります。使い回せる機会は減ります。

**最初に全部を確保する方法もあります。** 起動時に予算いっぱいのメモリを1回で取り、自分で切り分けます。途中で確保に失敗することがなくなるので、家庭用ゲーム機でよく使われます。その代わり、すき間が散らばって使えなくなる問題を、自分で解決することになります。

**予算は、用途ごとに分けると扱いやすくなります。** 背景の流し込みと、画面の部品が同じ予算を取り合うと、大事なほうが負けることがあります。`BufferPool`を用途ごとに作れば、互いに影響しません。

**`load_file`が呼び出し側を止めることは、変わっていません。** 次章で、読み込みを別のスレッドに移します。

## 演習

1. **確認**：予算が100 KiBのプールで、30,000バイトを借りました。続けて70,000バイトを借りられますか。
2. **改造**：2倍の間を4段階に分け、5,000バイトの要求に5,120バイトを使うようにしてください。
3. **設計**：地図を切り替えるとき、古い地図のメモリを先に返すか、新しい地図を読み終えてから返すか、2つの方法を比べてください。

解答例は[付録E](appendix-e.md)にあります。

## 参考資料

- [cppreference：std::make_unique_for_overwrite](https://en.cppreference.com/w/cpp/memory/unique_ptr/make_unique)
