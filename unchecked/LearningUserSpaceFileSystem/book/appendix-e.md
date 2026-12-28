# 付録E　演習の解答例

設計の問題に、ただ1つの正解はありません。ここに挙げるのは一例です。コードは`code/answers/`にあり、本書のライブラリを使ってテストしています。「方針だけを示します」と書いたものは、コードを作って試していません。

## 第1章

**1.** 22バイト目（`0x16`）です。先頭を0と数え、10から13バイト分が続くので、最後は10 + 13 − 1 = 22です。

**2.** 同じ中身がすでにあれば書き足さず、目次に同じ位置を入れます。目次の2つの項目が同じ場所を指しても、読む側には何の問題もありません。

`code/answers/ch01_dedupe.cpp`（抜粋）：

```cpp
// 同じ中身がすでにあれば書き足さず、その位置を使い回す
std::vector<Item> pack(const std::vector<std::pair<std::string, std::string>>& sources,
                       std::string& image) {
    std::vector<Item> items;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        const auto& [name, body] = sources[i];
        std::uint64_t offset = image.size();
        for (std::size_t k = 0; k < i; ++k) {
            if (sources[k].second == body) {
                offset = items[k].offset;
                break;
            }
        }
        if (offset == image.size()) {
            image += body;
        }
        items.push_back({name, offset, body.size()});
    }
    return items;
}
```

ここでは全部を総当たりで比べています。ファイルが多いときにハッシュで速く見つける方法は、第20章で扱います。

**3.** 先頭に置くと、開いてすぐ1回で読めます。ただし、中身を書く前に目次の大きさを決めなければならず、項目が増えると後ろが全部ずれます。末尾に置くと、中身を書き終えてから目次を書けます。その代わり、目次の位置を先頭の決まった場所に記録しておき、読むときに1回移動します。本書は末尾を選びます（第16章）。

## 第2章

**1.** `static_assert`が失敗し、2番目の引数に書いた文（MSVCなら`build with /std:c++23, not /std:c++latest`）がエラーの中に表示されます。`config.hpp`はすべてのソースから読み込まれるので、同じエラーがファイルの数だけ出ます。もう一方の環境の値を変えても、`#if`で除かれるので何も起きません。

**2.** `CHECK_EQ`と同じ形で書けます。

`code/answers/ch02_check_lt.cpp`（抜粋）：

```cpp
template <class A, class B>
bool report_less(const A& a, const B& b, std::string_view expression, const char* file, int line) {
    const bool ok = a < b;
    return report(ok, expression, ok ? "" : show(a) + " vs " + show(b), file, line);
}

} // namespace hako::test

#define CHECK_LT(a, b)                                                                             \
    static_cast<void>(::hako::test::report_less((a), (b), #a " < " #b, __FILE__, __LINE__))
```

**3.** 続ければ、1回の実行でより多くの問題が分かります。欠点は、例外が飛んだ後の状態が信用できず、後のテストが巻き添えで失敗するかもしれないことです。テストどうしが状態を共有していなければ、続けるほうが便利です。その場合も、例外が飛んだテストは必ず失敗として数えます。

## 第3章

**1.** 筆者のWindows機では、64 KiBで約2.4倍、1 MiBで1倍を下回ったので、境目はその間にあります。`conditions`に128 KiBなどの行を加えると、範囲を絞れます。

**2.** `measure`で、`--cold`のときは`round`を1回だけにし、最初の1周を捨てずに記録します。方式の名前を受け取り、一致するものだけを`methods`に残します。1回の起動で1方式しか測れないのは、最初の方式が読んだデータがページキャッシュに残り、2番目の方式はもうコールドではなくなるからです。方式を変えるたびに、キャッシュを捨てる手順からやり直します。`prepare_dataset`が中身を読まずに再利用していることも確かめてください。再利用のときは生成し直した内容からチェック値を求めるので、ファイルは読まれません。

**3.** 設定ファイル500個はまとめます。筆者の環境の4 KiBの結果（ばらで約24マイクロ秒、まとめて約2マイクロ秒）を当てはめると、約12ミリ秒が約1ミリ秒になります。音楽は、速さの面ではどちらでも変わりません。曲の途中から少しずつ読むなら、開いたままにすることのほうが重要です。配布や差し替えの都合で決めてよいでしょう。

## 第4章

**1.** `Pod`の条件を満たさない、というエラーになります。`id`と`offset`の間に`std::uint32_t reserved;`を加え、すき間を名前のあるフィールドにすれば、条件を満たします。大きさは16バイトのまま変わりません。

**2.** 値を用意し、そのバイト列を読み込み先として渡します。

`code/answers/ch04_read_object.cpp`（抜粋）：

```cpp
// ファイルのoffsetから、Tを1個読む
template <hako::Pod T>
hako::Result<T> read_host_object(const std::filesystem::path& path, std::uint64_t offset) {
    T value{};
    HAKO_TRY(hako::read_host_file(path, offset, hako::writable_bytes_of(value)));
    return value;
}
```

**3.** 名前を持つ構造体に変えると、`not_found`が日常的に起こる検索で、毎回文字列を作ることになります。変えずに応えるなら、名前を知っている呼び出し側で記録します。例えば、読み込みの入口にある関数が、失敗したときだけ名前と`to_string(error)`を並べて出力します。

## 第5章

**1.** 結果は次のとおりです。

| 入力 | 結果 |
|---|---|
| `a/./b/..` | `a` |
| `...` | エラー（末尾の`.`） |
| `a/..b` | `a/..b`（`..`で始まる普通の名前） |
| `aux.c` | エラー（装置の名前） |
| `a /b` | エラー（名前の末尾の空白） |

**2.** 文字列としてつなぎ、`parse`に任せます。`..`の処理も、根より上に出る検査も、すでにそこにあります。

`code/answers/ch05_join.cpp`（抜粋）：

```cpp
// ディレクトリbaseから見た相対パスを、仮想パスに直す
std::expected<hako::VPath, hako::PathError> join(const hako::VPath& base,
                                                 std::string_view relative) {
    if (relative.starts_with('/')) {
        return std::unexpected(hako::PathError{hako::PathIssue::absolute, 0});
    }
    std::string text(base.view());
    if (!text.empty()) {
        text += '/';
    }
    return hako::VPath::parse(text += relative);
}
```

先頭の`/`を先に調べているのは、つないだ後では`models/enemy//x`となり、間違いが見えなくなるためです。

**3.** プログラムで使ったリテラルの一覧を集め、アーカイブの目次と突き合わせる方法があります。例えば、パスを1つのヘッダーに集めて定義し、そのヘッダーから一覧を作って、作成ツールに「この名前がすべて存在すること」を確かめさせます。実行時に見つからなかった`PathId`を記録するだけでは、その場面を通るまで気づけません。

## 第6章

**1.** `d`は{0, 2}、`e`は{1, 2}です。最後に空いた枠から使うので、`a`がいた枠0が先に使われます。どちらの枠も2回目なので、世代は2です。

**2.** ムーブした後は`vfs_`を`nullptr`にして、二重に閉じないようにします。

`code/answers/ch06_scoped_file.cpp`（抜粋）：

```cpp
// 開いたファイルを、スコープを抜けるときに閉じる
class ScopedFile {
public:
    static hako::Result<ScopedFile> open(hako::Vfs& vfs, hako::PathRef path) {
        return vfs.open(path).transform([&](auto file) { return ScopedFile(vfs, file); });
    }
    ScopedFile(ScopedFile&& other) noexcept
        : vfs_(std::exchange(other.vfs_, nullptr)), file_(other.file_) {}
    ScopedFile& operator=(ScopedFile&& other) noexcept {
        std::swap(vfs_, other.vfs_); // 今まで持っていたほうは、otherが閉じる
        std::swap(file_, other.file_);
        return *this;
    }
    ~ScopedFile() {
        if (vfs_) {
            static_cast<void>(vfs_->close(file_));
        }
    }
    hako::FileHandle get() const { return file_; }

private:
    ScopedFile(hako::Vfs& vfs, hako::FileHandle file) : vfs_(&vfs), file_(file) {}

    hako::Vfs* vfs_; // ムーブした後はnullptr
    hako::FileHandle file_;
};
```

デストラクターは失敗を伝えられないので、`close`の結果は捨てています。読み取りだけなら問題ありませんが、書き込んだファイルを閉じるときは、結果を確かめる必要があります。

**3.** 同時に開くファイルが4,096個までなら、番号は12ビット、世代は20ビットです。同時に数万個ある弾丸なら、番号と世代に16ビットずつが候補になります。ただし、世代を使い切った枠を捨てる方式では、使える回数の合計は「枠の数×世代の数」、つまり、どう分けても約43億回です。違うのは、同じ枠を使い続けたときに、どれだけ早く枠が減るかです。大量に作られて消えるものほど、早く使い切ります。その場合は64ビットのままにするか、世代が一周する危険を受け入れることになります。

## 第7章

**1.** `files_`の中は、`a.txt`、`a/x`、`a0`の順です。`.`、`/`、`0`は、文字コードがこの順に連続しています。`visit`に渡されるのは、`a.txt`、`a`（ディレクトリ）、`a0`の順です。

**2.** 新しい名前で書き終えてから、古い名前を消します。

`code/answers/ch07_rename.cpp`（抜粋）：

```cpp
// 新しい名前で書き終えてから、古い名前を消す
hako::Status rename(hako::MemoryFs& fs, const hako::VPath& from, const hako::VPath& to) {
    const auto info = fs.stat(from.id());
    HAKO_TRY(info);
    if (from == to) {
        return {}; // このまま進むと、最後に自分を消してしまう
    }
    const auto node = fs.open(from.id());
    HAKO_TRY(node);
    std::vector<std::byte> content(static_cast<std::size_t>(info->size));
    hako::Scratch scratch;
    const auto count = fs.read(*node, 0, content, scratch);
    fs.close(*node);
    HAKO_TRY(count);
    HAKO_TRY(fs.write_file(to, content));
    return fs.remove(from);
}
```

書き込みに失敗すれば、古い名前には手を付けずに戻ります。`from`と`to`が同じ場合を先に調べないと、書いたばかりのファイルを自分で消してしまいます。

**3.** 上限を超える書き込みは断り、元の内容を残すのが扱いやすい動作です。それを伝えるエラーの種類も必要です。開いたままの古い内容もメモリを使っているので、合計に含めるべきです。含めないと、開いたまま置き換えを繰り返すだけで、上限を超えてメモリを使えてしまいます。

## 第8章

**1.** どちらが残るかが、列挙の順序で決まります。同じデータを別の機械に写しただけで順序が変わり、別のほうが読まれることがあります。

**2.** ディレクトリを1段ずつ下りながら、大文字と小文字を区別せずに比べます。

`code/answers/ch08_suggest.cpp`（抜粋）：

```cpp
bool same_ignoring_case(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, {}, hako::detail::ascii_upper, hako::detail::ascii_upper);
}
```

`code/answers/ch08_suggest.cpp`（抜粋）：

```cpp
// 大文字と小文字だけが違うファイルを、dirの下から探す。restは残りのパス
std::optional<std::string> suggest(const hako::Vfs& vfs, std::string_view rest,
                                   const std::string& dir = "") {
    const std::size_t slash = rest.find('/');
    std::vector<std::string> candidates; // 一覧の途中で、別の一覧を始めないように集めておく
    const auto status = vfs.list(hako::VPath::parse(dir).value(), [&](const hako::DirItem& item) {
        if (item.is_directory == (slash != rest.npos) &&
            same_ignoring_case(item.name, rest.substr(0, slash))) {
            candidates.emplace_back(item.name);
        }
    });
    if (!status) {
        return std::nullopt;
    }
    for (const std::string& name : candidates) {
        const std::string path = dir.empty() ? name : dir + '/' + name;
        if (slash == rest.npos) {
            return path;
        }
        if (auto found = suggest(vfs, rest.substr(slash + 1), path)) {
            return found;
        }
    }
    return std::nullopt;
}
```

候補が複数ある場合に備え、片方で見つからなければ、もう片方も調べます。

**3.** `std::filesystem::last_write_time`で更新時刻を調べ、前回と違うファイルを読み直します。毎フレーム全部を調べるのは無駄です。筆者の環境では、一覧の作り直しが1ファイル当たり約2.6マイクロ秒でした。これを1万個に当てはめると約26ミリ秒で、60 fpsの1フレームを超えます。ゲームのウィンドウに戻ってきたときだけ調べるか、1フレームに数百個ずつ分けて調べます。

## 第9章

**1.** 次のとおりです。

| 開くパス | 選ばれる場所 | 渡されるパス |
|---|---|---|
| `a/b` | `a/b` | 空（見つからない） |
| `a/bc` | `a` | `bc` |
| `a/b/c` | `a/b` | `c` |
| `ab` | 根 | `ab` |

**2.** マウントに失敗したときは、オブジェクトを作らないことが大切です。作ってしまうと、もともとあったものを、デストラクターが取り外してしまいます。

`code/answers/ch09_scoped_mount.cpp`（抜粋）：

```cpp
class ScopedMount {
public:
    static hako::Result<ScopedMount> create(hako::Vfs& vfs, hako::VPath at,
                                            std::shared_ptr<hako::FileSystem> fs) {
        HAKO_TRY(vfs.mount(at, fs)); // 失敗したら、取り外すものもない
        return ScopedMount(vfs, std::move(at), std::move(fs));
    }
    ScopedMount(ScopedMount&&) noexcept = default; // fs_が空になるので、二重に外さない
    ScopedMount& operator=(ScopedMount&&) = delete;
    ~ScopedMount() {
        if (fs_) {
            static_cast<void>(vfs_->unmount(at_, *fs_));
        }
    }

private:
    ScopedMount(hako::Vfs& vfs, hako::VPath at, std::shared_ptr<hako::FileSystem> fs)
        : vfs_(&vfs), at_(std::move(at)), fs_(std::move(fs)) {}

    hako::Vfs* vfs_;
    hako::VPath at_;
    std::shared_ptr<hako::FileSystem> fs_;
};
```

**3.** 切り替える方法なら、ゲームコードは常に`save/slot1`と書けます。別のプレイヤーのデータに、間違って触れることもありません。画面分割のように2人のデータを同時に読むなら、パスで分けるほうが簡単です。切り替える方法では、前のプレイヤーのファイルが開いたまま残っていないかにも注意が必要です。

## 第10章

**1.** `a`は優先度20の層、`b`は優先度10の層のものが見えます。`c`は見えません。

**2.** `Vfs`の`list`には、すでに重ねた結果が現れます。それを順にたどって写すだけです。

`code/answers/ch10_flatten.cpp`（抜粋）：

```cpp
// dirの下で見えているファイルを、全部outに写す
hako::Status flatten(hako::Vfs& vfs, const std::string& dir, hako::MemoryFs& out) {
    std::vector<std::pair<std::string, bool>> items;
    HAKO_TRY(vfs.list(hako::VPath::parse(dir).value(), [&](const hako::DirItem& item) {
        const std::string prefix = dir.empty() ? "" : dir + '/';
        items.emplace_back(prefix + std::string(item.name), item.is_directory);
    }));
    for (const auto& [name, is_directory] : items) {
        if (is_directory) {
            HAKO_TRY(flatten(vfs, name, out));
            continue;
        }
        const hako::VPath path = hako::VPath::parse(name).value();
        const auto info = vfs.stat(path);
        HAKO_TRY(info);
        std::vector<std::byte> content(static_cast<std::size_t>(info->size));
        const auto file = vfs.open(path);
        HAKO_TRY(file);
        const auto count = vfs.read(*file, 0, content);
        HAKO_TRY(vfs.close(*file));
        HAKO_TRY(count);
        HAKO_TRY(out.write_file(path, content));
    }
    return {};
}
```

写した先には、削除の印が残りません。下の層がなければ、印は必要ないからです。

**3.** `help.txt.deleted`のような特別な名前の空ファイルを置く方法と、消す名前を並べた一覧ファイルを1個置く方法があります。前者は、1個ずつ扱えるので、複数の人が編集してもぶつかりません。その代わり、`.deleted`で終わる本物のファイルは使えなくなります。後者は使えない名前が1個で済みますが、編集が1か所に集中します。どちらの場合も、特別な名前は一覧に見せず、`VPath`の規則とは別に「使えない名前」として文書に書いておきます。

## 第11章

**1.** 次のとおりです。

| 操作 | 結果 |
|---|---|
| 位置100に0バイト書く | 成功。何も書かない |
| 位置0から100バイト読む | 成功 |
| 位置60から41バイト読む | `end_of_file`（60 + 41 = 101で、1バイト足りない） |
| `resize(50)`の後に、位置50から0バイト読む | 成功 |

**2.** 書き込みと`resize`だけを断ります。

`code/answers/ch11_read_only.cpp`（抜粋）：

```cpp
// 読み込みだけを通す。[単一]
class ReadOnlyDevice : public hako::BlockDevice {
public:
    explicit ReadOnlyDevice(hako::BlockDevice& inner) : inner_(inner) {}

    hako::Status read_at(std::uint64_t offset, hako::MutableByteSpan dst) override {
        return inner_.read_at(offset, dst);
    }
    hako::Status write_at(std::uint64_t, hako::ByteSpan) override {
        return hako::fail(hako::Error::invalid_argument);
    }
    hako::Status flush() override { return {}; } // 書いたものがないので、することもない
    std::uint64_t size() const override { return inner_.size(); }
    hako::Status resize(std::uint64_t) override {
        return hako::fail(hako::Error::invalid_argument);
    }
    hako::DeviceCaps caps() const override { return inner_.caps(); }

private:
    hako::BlockDevice& inner_;
};
```

解答例では`invalid_argument`を使いました。「読み取り専用のものに書こうとした」のは、呼び出し方の誤りだと考えたからです。`no_space`は避けます。容量を空ければ書ける、という誤解を招くためです。呼び出す側が区別して扱う必要が出てきたら、専用の種類を加えます。

**3.** `MemoryDevice`では、コピーがなくなって得をします。OSの機能でファイルをメモリに対応づける保存先でも同じです。ファイルから読む保存先では、返すデータを置く場所を保存先の側で確保し、いつ捨ててよいかも管理しなければなりません。有効な期間は「次に同じ保存先を操作するまで」と決めるのが簡単ですが、2か所のデータを同時に使えなくなります。長く使えるようにするには、使い終わったことを知らせる仕組みが必要です。これは第33章で扱うバッファの寿命の問題です。

## 第12章

**1.** 次のとおりです。

| 起きたこと | データ |
|---|---|
| `write_at`の直後に、プログラムが強制終了された | 残るとは限らない。まだプログラムの中のバッファにあるかもしれない |
| `flush`の後に、プログラムが強制終了された | 残る。OSのページキャッシュに届いている |
| `flush`の直後に、電源が落ちた | 残るとは限らない |

**2.** すべての操作を、同じロックで守ります。

`code/answers/ch12_locked.cpp`（抜粋）：

```cpp
// 別の保存先を、複数のスレッドから使えるようにする。1度に進むのは1つの操作だけ
class LockedDevice : public hako::BlockDevice {
public:
    explicit LockedDevice(hako::BlockDevice& inner) : inner_(inner) {}

    hako::Status read_at(std::uint64_t offset, hako::MutableByteSpan dst) override {
        const std::scoped_lock lock(mutex_);
        return inner_.read_at(offset, dst);
    }
    hako::Status write_at(std::uint64_t offset, hako::ByteSpan src) override {
        const std::scoped_lock lock(mutex_);
        return inner_.write_at(offset, src);
    }
    hako::Status flush() override {
        const std::scoped_lock lock(mutex_);
        return inner_.flush();
    }
    std::uint64_t size() const override {
        const std::scoped_lock lock(mutex_);
        return inner_.size();
    }
    hako::Status resize(std::uint64_t size) override {
        const std::scoped_lock lock(mutex_);
        return inner_.resize(size);
    }
    hako::DeviceCaps caps() const override {
        return {.concurrent_read = true, .durable_flush = inner_.caps().durable_flush};
    }

private:
    hako::BlockDevice& inner_;
    mutable std::mutex mutex_;
};
```

`concurrent_read`は「同時に呼んでよいか」を表すので、`true`を返します。ただし、同時に進むわけではないので、速くはなりません。この違いが大切になったら、同時に出すと得をする要求の数を、別の項目として`DeviceCaps`に加えます。

**3.** 表示を消してよいのは、`durable_flush`が`true`の保存先で、最後の`flush`が成功した後です。`false`の場合、標準C++の範囲では、いつ消してよいかを知る方法がありません。`flush`の成功後に、余裕を見て数秒待ってから消すのが現実的ですが、保証にはなりません。書きかけのデータが残っても前回のセーブを読めるように、古いファイルを残して別の名前で書くことも必要です。

## 第13章

**1.** 24バイトです。`kind`の後ろに7バイト、`flags`の後ろに2バイトのすき間ができます。大きい順に`size`、`count`、`flags`、`kind`と並べ、最後に`u8 reserved`を足すと、16バイトになります。

**2.** ビット列をそのまま整数として扱います。

`code/answers/ch13_float.cpp`（抜粋）：

```cpp
constexpr std::uint32_t to_disk(float value) {
    return std::bit_cast<std::uint32_t>(value);
}
```

`code/answers/ch13_float.cpp`（抜粋）：

```cpp
constexpr float from_disk(std::uint32_t bits) {
    return std::bit_cast<float>(bits);
}
```

1.5のビット列は`0x3FC00000`なので、ディスクには`00 00 c0 3f`と並びます。本書の3環境では、`float`は同じ規格（IEEE 754）の32ビットです。

形式が変わるので、本物のデータなら`version`も上げます。

**3.** 配列を64バイトに増やすと、1個の記録が32バイトから80バイトになります。ほとんどの名前が短ければ、大半は0です。その代わり、位置の計算は簡単なままで、名前を後から書き換えるのも簡単です。別の場所にまとめる方法は、無駄がなく、長さの制限もほとんどありません。しかし、記録を読むために2か所を見る必要があり、名前を長く書き換えると、後ろの名前をずらすことになります。書き換える小さな表なら前者、一度作ったら変えない大きな表なら後者が向きます。第16章のアーカイブは後者を選びます。

## 第14章

**1.** `bad_version`です。版が違えば、CRCがどこにあるかも、何を対象に計算したかも分かりません。確かめようがないものを、壊れていると判断してはいけません。

**2.** 4バイトを一度に`crc`へ混ぜ、4個の表を1回ずつ引きます。

`code/answers/ch14_crc_by4.cpp`（抜粋）：

```cpp
std::uint32_t crc32c_by4(hako::ByteSpan bytes, std::uint32_t crc = 0) {
    crc = ~crc;
    for (; bytes.size() >= 4; bytes = bytes.subspan(4)) {
        for (std::size_t i = 0; i < 4; ++i) {
            crc ^= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
        }
        crc = tables[3][crc & 0xFF] ^ tables[2][(crc >> 8) & 0xFF] ^ tables[1][(crc >> 16) & 0xFF] ^
              tables[0][crc >> 24];
    }
    return hako::crc32c(bytes, ~crc); // 残りの0〜3バイト
}
```

`tables[k]`は、「そのバイトの後ろに、0が*k*個続いた場合」の値です。4バイトの影響を別々に求めてから、まとめて合わせています。1回ごとに前の結果を待つ必要がなくなります。何倍速くなるかは、`hako-bench hash-speed`に加えて測ってみてください。

**3.** 全体で1個のハッシュなら、壊れていることは分かりますが、場所は分かりません。100 GB全部をダウンロードし直すことになります。1 MiBごとの一覧があれば、壊れた1 MiBだけを取り直せます。一覧の大きさは、128ビットのハッシュなら約10万個で約1.5 MBです。一覧そのものが壊れていないことは、一覧全体のハッシュで確かめます。この方法は、第28章のマニフェストで使います。

## 第15章

**1.** `read_array`なら2回です。ヘッダーに1回、記録に1回です。1個ずつなら、ヘッダーを含めて50,001回です。項目の大きさは、回数には関係ありません。

**2.** 読み込む先を少しずつ進めます。

`code/answers/ch15_in_parts.cpp`（抜粋）：

```cpp
// 1回の要求をpart_bytes以下に分けて読む。1回読むごとに、読み終えたバイト数を知らせる
template <hako::OnDisk T, class Progress>
hako::Result<std::vector<T>> read_array_in_parts(hako::BlockDevice& device, std::uint64_t offset,
                                                 std::size_t count, std::size_t part_bytes,
                                                 Progress progress) {
    assert(part_bytes > 0);
    std::vector<T> values(count);
    const hako::MutableByteSpan all = hako::writable_bytes_of(values);
    for (std::size_t done = 0; done < all.size();) {
        const std::size_t size = std::min(part_bytes, all.size() - done);
        HAKO_TRY(device.read_at(offset + done, all.subspan(done, size)));
        done += size;
        progress(done);
    }
    return values;
}
```

分ける位置は、項目の境目でなくてもかまいません。全部読み終わるまで、配列の中身を使わないからです。

**3.** `std::unordered_map`は、項目を別々のメモリに置き、ポインターでつないでいます。ポインターの値はメモリ上の番地なので、次にプログラムを起動したときには意味がありません。中の並び方も、標準ライブラリの実装ごとに違います。

一括で読めるようにするには、全体を1つの配列にし、ポインターの代わりに「配列の何番目か」という番号でつなぎます。項目を並べ替えて二分探索する方法と、ハッシュ値で置き場所を決める表を配列として作る方法があります。第18章で両方を作って比べます。

## 第16章

**1.** 項目の`offset`は`0x40`、`size`は6なので、`0x40`から6バイトの`hako!!`が中身です。名前は、名前の部分の先頭から5バイト目の7文字なので、`d/b.txt`です。

**2.** 名前の終わりまでを1回で読み、部分ごとに写します。次のコードは、第24章の形式に合わせてあります。項目の表と名前の間に、ディレクトリとチャンクの表が増えています。

`code/answers/ch16_toc_at_once.cpp`（抜粋）：

```cpp
// 項目の表から名前の終わりまでを、1回で読む
hako::Result<EntriesAndNames> read_entries_and_names(hako::BlockDevice& from,
                                                     const hako::ArchiveHeader& header) {
    const std::size_t entries_size = header.entry_count * sizeof(hako::EntryRecord);
    const std::size_t names_at = entries_size + header.dir_count * sizeof(hako::DirRecord) +
                                 header.chunk_count * sizeof(hako::ChunkRecord);
    std::vector<std::byte> all(names_at + header.names_size);
    HAKO_TRY(from.read_at(header.toc_offset, all));

    EntriesAndNames result;
    result.entries.resize(header.entry_count);
    if (entries_size > 0) {
        std::memcpy(result.entries.data(), all.data(), entries_size);
    }
    result.names.assign(reinterpret_cast<const char*>(all.data()) + names_at, header.names_size);
    return result;
}
```

要求は減りますが、一度全体を置くメモリと、コピーが増えます。第15章の測定と同じように、目次が小さいうちは差がほとんど出ません。

**3.** 目次がなくても読めますが、1個のファイルを探すには、先頭から順に見出しを読んでいくしかありません。平均で、ファイル数の半分の回数です。目次も置けば、目次を失ったときに、見出しをたどって中身を復元できるという利点が残ります。1個ずつ書き足すだけでよいので、作るのも簡単です。その代わり、一覧を得るには全体を飛び飛びに読む必要があり、100 GBのアーカイブではマウントに時間がかかります。ZIPは両方を持つ形式で、中身の直前と末尾の目次の両方に名前があります。

## 第17章

**1.** 同じ入力から作っても、作るたびにファイルが変わります。「配布したものと同じか」をハッシュで確かめられなくなり、中身が変わっていなくても、パッチに差分が入ります。日時が必要なら、アーカイブの外に置きます。

**2.** パスの一覧を作った後で、不要なものを除きます。

`code/answers/ch17_filter.cpp`（抜粋）：

```cpp
// 名前がendingのどれかで終わるパスを除く
void remove_by_extension(std::vector<hako::VPath>& paths,
                         std::span<const std::string_view> endings) {
    std::erase_if(paths, [&](const hako::VPath& path) {
        for (const std::string_view ending : endings) {
            if (path.view().ends_with(ending)) {
                return true;
            }
        }
        return false;
    });
}
```

`ends_with(".psd")`と比べているので、`psd`という名前のファイルは残ります。

**3.** 前回の入力の一覧に、パス、大きさ、中身のハッシュを記録しておきます。変わっていないファイルは、前回のアーカイブからチャンクをそのまま写せば、圧縮をやり直さずに済みます。それでも100 GBの書き込みは残ります。書き込みも減らしたいなら、変わった分だけの追加アーカイブを作り、開発中は重ねて使います（第26章）。前回の記録を信用してよいかを確かめるために、出荷用は最初から作るのが安全です。

## 第18章

**1.** 枠は8個なので、ハッシュの下位3ビットが始点です。`0x05`は5番、`0x0d`も5番から始まるので6番、`0x06`は6番が埋まっているので7番に入ります。`0x15`は5番から始め、5、6、7、0番の4個を見て、0番が空きなので「ない」と分かります。

**2.** 枠の上位32ビットに、ハッシュの上位32ビットを入れます。

`code/answers/ch18_wide_slots.cpp`（抜粋）：

```cpp
std::uint32_t find_wide(std::span<const std::uint64_t> slots, std::span<const std::uint64_t> hashes,
                        std::uint64_t hash, int& entry_reads) {
    for (std::size_t at = hash & (slots.size() - 1); slots[at] != 0;
         at = (at + 1) & (slots.size() - 1)) {
        if (slots[at] >> 32 != hash >> 32) {
            continue; // 別のファイル。項目の表を見なくても分かる
        }
        const auto index = static_cast<std::uint32_t>(slots[at] & 0xFFFFFFFF) - 1;
        ++entry_reads;
        if (hashes[index] == hash) {
            return index;
        }
    }
    return 0xFFFFFFFF;
}
```

別のファイルなら、枠だけを見て読み飛ばせます。ここでは回数だけを確かめました。時間が短くなるかは、`lookup`に加えて測ってください。項目の表を見るのは、ほぼ見つかったときだけになります。枠の表は2倍の大きさになります。存在しないファイルをよく探すゲームでは、得になりやすい方法です。

**3.** ハッシュが一致した後で、名前も比べます。`open`には名前を渡さなければならなくなり、コンパイル時に計算したIDだけでは開けなくなります。費用は、名前の部分のメモリを1回見る分だけです。作成時に衝突を検査しているアーカイブでは、比べても結果は変わりません。検査していないファイルを加えられる仕組み、例えば利用者が作った追加データを読む場合に意味があります。

## 第19章

**1.** ファイルの項目は、0番が`4`、1番が`x/1`、2番が`x/2`、3番が`y/z/3`です。

| 番号 | ディレクトリ | `first_entry`、個数 | `first_dir`、個数 |
|---:|---|---|---|
| 0 | 根 | 0、1 | 1、2 |
| 1 | `x` | 1、2 | 3、0 |
| 2 | `y` | —、0 | 3、1 |
| 3 | `y/z` | 3、1 | 4、0 |

個数が0のときの始まりの番号には、意味がありません。

**2.** まだ調べていないディレクトリを、配列に積んでいきます。

`code/answers/ch19_list_all.cpp`（抜粋）：

```cpp
hako::Result<std::vector<std::string>> list_all(const hako::FileSystem& fs,
                                                const hako::VPath& dir) {
    std::vector<std::string> files;
    std::vector<std::string> pending{std::string(dir.view())};
    while (!pending.empty()) {
        const std::string current = std::move(pending.back());
        pending.pop_back();
        const std::string prefix = current.empty() ? "" : current + "/";
        HAKO_TRY(fs.list(hako::VPath::parse(current).value(), [&](const hako::DirItem& item) {
            (item.is_directory ? pending : files).push_back(prefix + std::string(item.name));
        }));
    }
    return files;
}
```

`list`の途中で別のディレクトリの`list`を呼ばず、名前を写してから次へ進みます。渡された名前は、呼ばれている間しか有効でないからです。幅優先の並びでは、同じ深さの別のディレクトリが間に入るので、子孫のファイルが続いた番号になるとは限りません。

**3.** 深さ優先に並べ、各項目に「自分の下が終わる位置」を書くと、子孫を全部返すのは、連続した範囲を1回読むだけになります。その代わり、直下だけを返すには、下の階層を飛び越えながら進む必要があります。兄弟が連続しないので、二分探索も使えません。ファイル選択の画面のように直下だけを見る使い方なら幅優先、丸ごと読み込む使い方が多いなら深さ優先が向きます。

## 第20章

**1.** 1,536（512 × 3）から始まります。すき間は236バイトです。

**2.** `open`には、ハッシュしか渡されません。名前との対応を、先に作っておきます。

`code/answers/ch20_record.cpp`（抜粋）：

```cpp
class RecordingFs : public hako::FileSystem {
public:
    RecordingFs(std::shared_ptr<hako::FileSystem> inner, std::span<const hako::VPath> paths)
        : inner_(std::move(inner)) {
        for (const hako::VPath& path : paths) {
            names_.emplace(path.id().value, path.view());
        }
    }
    // 1行に1個ずつ。hako-packにそのまま渡せる
    const std::string& order() const { return order_; }

    hako::Result<hako::FileInfo> stat(hako::PathId path) const override {
        return inner_->stat(path);
    }
    hako::Result<hako::Node> open(hako::PathId path) override {
        auto node = inner_->open(path);
        const auto name = names_.find(path.value);
        if (node && name != names_.end() && seen_.insert(path.value).second) {
            order_ += name->second + "\n"; // 2回目からは記録しない
        }
        return node;
    }
    hako::Result<std::size_t> read(hako::Node node, std::uint64_t offset, hako::MutableByteSpan dst,
                                   hako::Scratch& scratch) override {
        return inner_->read(node, offset, dst, scratch);
    }
    void close(hako::Node node) override { inner_->close(node); }
    hako::Status list(const hako::VPath& dir, hako::DirVisitor visit) const override {
        return inner_->list(dir, visit);
    }

private:
    std::shared_ptr<hako::FileSystem> inner_;
    std::map<std::uint64_t, std::string> names_;
    std::set<std::uint64_t> seen_;
    std::string order_;
};
```

同じファイルを2回開いても、記録するのは最初の1回だけです。

**3.** 複製すると、どちらのステージも1続きに読めます。容量は200個分増え、パッチでも両方が変わります。共通の場所にまとめると、要求が1、2回増えるだけです。読み取り位置の移動に時間がかかるハードディスクでは複製の利点が大きく、SSDでは小さくなります。SSDを前提にするなら、共通の場所にまとめるのを出発点にして、測って困ったときだけ複製します。

## 第21章

**1.** 最初のトークン`20`は、リテラル2個（`ab`）と、長さ4の一致です。オフセット2なので`abab`が続きます。次の`a0`はリテラル10個で、`cdefghijkl`です。展開すると`abababcdefghijkl`、16バイトです。

**2.** 展開と同じ順に読み、写す代わりに数えます。

`code/answers/ch21_tokens.cpp`（抜粋）：

```cpp
// 写す代わりに、長さだけを数える
Lz4Stats inspect_lz4(hako::ByteSpan packed) {
    Lz4Stats stats;
    std::size_t at = 0;
    const auto next = [&] { return std::to_integer<std::size_t>(packed[at++]); };
    const auto length = [&](std::size_t value) {
        for (std::size_t more = 255; value >= 15 && more == 255; value += more) {
            more = next();
        }
        return value;
    };
    while (true) {
        const std::size_t token = next();
        ++stats.sequences;
        const std::size_t literals = length(token >> 4);
        stats.literal_bytes += literals;
        at += literals;
        if (at == packed.size()) {
            return stats;
        }
        at += 2; // オフセット
        const std::size_t match = length(token & 15) + 4;
        stats.match_bytes += match;
        stats.longest_match = std::max(stats.longest_match, match);
    }
}
```

**3.** 装置と共有するメモリには、CPUのキャッシュを使わないものがあります。書くのは速くても、読むと1回ごとに装置まで取りに行くので、とても遅くなります。LZ4の一致は、書いた内容を読み返す処理そのものです。普通のメモリに展開してから、できあがったものを1回でコピーします。コピーが増えても、読み返すよりずっと速くなります。

## 第22章

**1.** 最初のトークンは、リテラル1個、一致のオフセット1です。1バイト目を書き、それを1バイト前から繰り返します。最後の5バイトはリテラルにする規則なので、一致の長さは94です。その後に、リテラル5個のトークンが続きます。

**2.** 枠を2個の配列にし、両方の長さを調べます。

`code/answers/ch22_two_candidates.cpp`（抜粋）：

```cpp
        std::array<std::uint32_t, 2>& slot = last_seen[(head * 2654435761u) >> (32 - hash_bits)];
        std::size_t from = 0;
        std::size_t length = 0;
        for (const std::size_t candidate : slot) {
            if (candidate == 0 || at - (candidate - 1) > max_offset ||
                load32(data + candidate - 1) != head) {
                continue;
            }
            std::size_t same = min_match;
            while (at + same < plain.size() - last_literals &&
                   data[candidate - 1 + same] == data[at + same]) {
                ++same;
            }
            if (same > length) { // 同じ長さなら、近いほうを使う
                from = candidate - 1;
                length = same;
            }
        }
        slot = {static_cast<std::uint32_t>(at + 1), slot[0]};
```

参考として、WSL2のGCCで、第22章と同じデータを使って測りました。tableは34.7%から33.3%、meshは51.1%から50.5%に縮みました。圧縮の時間は、それぞれ1.9倍と1.7倍になりました。

いつも縮むとは限りません。短い行だけを並べた別のデータでは、1%大きくなりました。目の前で長い一致を選んだために、その次の区切りが悪くなることがあるからです。

**3.** 例えば`--level fast`と`--level best`を加えます。同じ入力でも、指定が違えばアーカイブも違うものになるので、再現できるのは「同じ入力、同じ指定、同じ版のツール」という条件の下です。圧縮のしかたを改良したときも結果が変わるので、ツールの版を記録しておきます。

## 第23章

**1.** 200,000 ÷ 65,536 = 3あまり3,392なので、4個です。131,000 ÷ 65,536 = 1あまり65,464なので、チャンク1の終わりの72バイトと、チャンク2の初めの128バイトを使います。

**2.** `pack`が拡張子を見て、`add`に「圧縮しない」という引数を渡します。`append_chunk`の`if`に、その条件を加えます。16分の1以上縮むチャンクが1個もなければ、できあがるアーカイブは同じです。圧縮済みの形式でも、先頭の説明の部分などは縮むことがあり、その場合は少し大きくなります。

**3.** 項目の`flags`の一部に、チャンクの大きさを2の何乗かで書きます。`read`では、ヘッダーの`chunk_size`の代わりに、項目から求めた値で割ります。項目の数だけ値を持っても、大きさは増えません。

## 第24章

**1.** 項目は2個並んでいて、先頭は`a.txt`です。`size`は5、`first_chunk`は1、`name_offset`は0、`name_length`は5です。チャンクの表は`0x110`からで、1番は`0x120`にあります。その`offset`が`0x90`なので、中身は`0x90`からの`hello`です。

**2.** 少しずつ読んで、書き出します。

`code/answers/ch24_extract.cpp`（抜粋）：

```cpp
// 1 MiBずつ読んで書く。大きなファイルでも、使うメモリは一定
hako::Status extract(hako::FileSystem& fs, hako::PathId path, std::ostream& out) {
    const auto node = fs.open(path);
    HAKO_TRY(node);
    hako::Scratch scratch;
    std::vector<std::byte> buffer(1 << 20);
    for (std::uint64_t offset = 0;;) {
        const auto count = fs.read(*node, offset, buffer, scratch);
        HAKO_TRY(count);
        if (*count == 0) {
            break;
        }
        out.write(reinterpret_cast<const char*>(buffer.data()),
                  static_cast<std::streamsize>(*count));
        offset += *count;
    }
    fs.close(*node);
    return out.flush() ? hako::Status() : hako::fail(hako::Error::io);
}
```

`path`は、`VPath::parse(argv[3])`で作ります。

**3.** まず、どこで時間がかかっているかを測ります。読み込みが遅いなら、位置の順に大きくまとめて読みます。CRC32Cの計算が遅いなら、複数のスレッドに分けるか、CPUの専用命令を使います。進み具合を表示し、裏で実行して遊びながら待てるようにする方法もあります。「落ちた」という記録が残っているなら、最後に読んでいたファイルから先に調べると、早く結果が出ることがあります。

## 第25章

**1.** 100 GB ÷ 6 MB/sは約16,700秒で、4時間半ほどです。変わった5%は5 GBなので、約830秒、14分ほどになります。

**2.** 消えたファイルと加わったファイルのハッシュを求め、同じ組を抜き出します。両方に同じ中身のファイルが何個もあるときは、1個ずつ対にします。

`code/answers/ch25_renames.cpp`（抜粋）：

```cpp
// 中身の同じ組を、removedとaddedから抜き出す
hako::Result<std::vector<Rename>> take_renames(hako::FileSystem& from, hako::FileSystem& to,
                                               hako::Changes& changes) {
    std::multimap<hako::Hash128, hako::VPath> removed;
    for (const hako::VPath& path : changes.removed) {
        const auto hash = hash_of(from, path);
        HAKO_TRY(hash);
        removed.emplace(*hash, path);
    }
    std::vector<Rename> renames;
    std::vector<hako::VPath> added;
    for (const hako::VPath& path : changes.added) {
        const auto hash = hash_of(to, path);
        HAKO_TRY(hash);
        if (const auto found = removed.find(*hash); found != removed.end()) {
            renames.push_back({found->second, path});
            std::erase(changes.removed, found->second);
            removed.erase(found);
        } else {
            added.push_back(path);
        }
    }
    changes.added = std::move(added);
    return renames;
}
```

**3.** たとえば、毎日遊ぶ人の多いオンラインゲームなら、配布量と、更新が終わるまでの時間を大切にするでしょう。大きな1人用のゲームなら、更新の回数が少ないので、作りの簡単さを優先できます。「空き容量が2倍必要」と表示されたことがあれば、更新中の安全を優先した設計だったのかもしれません。

## 第26章

**1.** v2には、`a`の削除の印だけが入ります。v3には、`a`の中身がもう一度入ります。v3は、1つ前のv2との違いから作るからです。いちばん下の層に同じデータがあっても、使い回しません。

**2.** 上の層から順に、すでに現れた名前を集合に入れていきます。同じ中身のファイルはデータを共有しているので、見えているファイルがまだ使っている位置は数えません。

`code/answers/ch26_hidden.cpp`（抜粋）：

```cpp
// 上の層に同じ名前があるか、消されたファイルの、書かれているデータの合計
std::uint64_t hidden_bytes(const Layers& layers) {
    std::set<std::string, std::less<>> covered; // これより上の層にある名前
    std::uint64_t total = 0;
    for (std::size_t i = layers.size(); i-- > 0;) {
        std::set<std::uint64_t> used;                  // 見えているデータの位置
        std::map<std::uint64_t, std::uint64_t> hidden; // 位置から大きさ
        std::vector<std::string> names;
        layers[i]->for_each_file(
            [&](std::string_view path, std::uint64_t, hako::ArchiveFs::Extent extent) {
                names.emplace_back(path);
                if (covered.contains(path)) {
                    hidden.emplace(extent.offset, extent.size);
                } else {
                    used.insert(extent.offset);
                }
            });
        for (const auto& [offset, size] :
             hidden) { // 同じ中身の別のファイルが、まだ使っていることがある
            total += used.contains(offset) ? 0 : size;
        }
        covered.insert(names.begin(), names.end());
        for (const std::string_view path : layers[i]->removed_paths()) {
            covered.emplace(path);
        }
    }
    return total;
}
```

**3.** 重ねた結果の表を、アーカイブと同じように、位置で参照できる形にしてファイルに書きます。中には、使った全部の層の`toc_hash`を並べておきます。起動時に層の`toc_hash`と比べ、1つでも違えば作り直します。この表は、アーカイブからいつでも作れるので、壊れても失うものはありません。

## 第27章

**1.** 順序だけを保つと、大きくなったファイルより後ろが全部ずれます。先頭近くで起きたので、10 GBのほとんどが変わります。位置も保つと、変わるのは、新しい中身を置いた場所と、ヘッダーと、目次です。1 MiBの区切りなら、数個で済みます。

**2.** 指されている範囲を、位置をキーにして集めます。同じ位置は1回だけ数えます。

`code/answers/ch26_hidden.cpp`（抜粋）：

```cpp
// データの領域のうち、どのファイルからも指されていない割合。詰め物も含む
double unused_ratio(const hako::ArchiveFs& archive) {
    std::map<std::uint64_t, std::uint64_t> used;
    archive.for_each_file([&](std::string_view, std::uint64_t, hako::ArchiveFs::Extent extent) {
        used.emplace(extent.offset, extent.size);
    });
    const std::uint64_t all = archive.header().toc_offset - sizeof(hako::ArchiveHeader);
    std::uint64_t pointed = 0;
    for (const auto& [offset, size] : used) {
        pointed += size;
    }
    return all == 0 ? 0 : static_cast<double>(all - pointed) / static_cast<double>(all);
}
```

`hako-pack`では、`--after`で作り終えたアーカイブをマウントし、この値を表示します。

**3.** 言語ごとに1個のアーカイブに分け、選んだ言語だけを`Vfs`で重ねます。使わない言語を受け取らずに済み、台詞だけを直した更新では、ほかの言語のアーカイブは変わりません。代わりに、切り替える単位が増えます。本体と音声の版の組み合わせを、間違えないようにする仕組みが要ります（第30章の演習3）。

## 第28章

**1.** 100 GB ÷ 30 KBは約333万個です。1個の記録が32バイトなので、約107 MBになります。

**2.** マニフェストの断片は位置の順に並んでいるので、1つ前の範囲の終わりと比べるだけです。

`code/answers/ch28_ranges.cpp`（抜粋）：

```cpp
std::vector<Range> ranges_to_fetch(const hako::Manifest& old, const hako::Manifest& wanted) {
    std::set<hako::Hash128> have;
    for (const hako::PieceRecord& piece : old.pieces) {
        have.insert(piece.hash);
    }
    std::vector<Range> ranges;
    for (const hako::PieceRecord& piece : wanted.pieces) { // 位置の順に並んでいる
        if (have.contains(piece.hash)) {
            continue;
        }
        if (!ranges.empty() && ranges.back().offset + ranges.back().size == piece.offset) {
            ranges.back().size += piece.size;
        } else {
            ranges.push_back({piece.offset, piece.size});
        }
    }
    return ranges;
}
```

**3.** いくつかのチャンクをまとめて1個の断片にすれば、数が減ります。その代わり、1個のチャンクが変わっただけで、まとめた全部を受け取ることになります。マニフェスト自体を分け、「マニフェストの断片」のハッシュだけを先に受け取る方法もあります。変わっていない部分を受け取らずに済みますが、やり取りの回数が増えます。

## 第29章

**1.** `abcdefghijxyz`です。`00`はリテラルなし、`0a 00`は10文字を先頭から写す、`03`は3文字のリテラルで、`78 79 7a`は`xyz`です。

**2.** `apply_delta`と同じ順に読み、写す代わりに文字にします。

`code/answers/ch29_show_delta.cpp`（抜粋）：

```cpp
std::string show_delta(hako::ByteSpan delta, std::size_t new_size) {
    std::size_t in = 0;
    const auto number = [&] {
        std::uint64_t value = 0;
        for (int shift = 0;; shift += 7) {
            const auto byte = std::to_integer<std::uint64_t>(delta[in++]);
            value |= (byte & 0x7F) << shift;
            if (byte < 0x80) {
                return value;
            }
        }
    };
    std::string lines;
    std::size_t out = 0;
    std::int64_t expected = 0;
    while (out < new_size) {
        if (const auto literals = static_cast<std::size_t>(number()); literals > 0) {
            lines += std::format("add {}\n", literals);
            in += literals;
            out += literals;
        }
        if (out == new_size) {
            break;
        }
        const std::uint64_t length = number();
        const std::uint64_t jump = number(); // 0、-1、1、-2……の順に、0、1、2、3……
        const auto half = static_cast<std::int64_t>(jump / 2);
        const std::int64_t source = expected + (jump % 2 == 1 ? -half - 1 : half);
        lines += std::format("copy {} from {}\n", length, source);
        out += static_cast<std::size_t>(length);
        expected = source + static_cast<std::int64_t>(length);
    }
    return lines;
}
```

**3.** 新しいチャンクの1個ごとに、古いファイルの同じ位置の前後64 KiBしか見ません。中身が10 MBずれているので、元のデータは見つからず、ほぼ全体が`data`になります。10 MBは64 KiBの倍数とは限らないので、断片のハッシュも一致しません。

改善するには、古いファイル全体を一定の間隔で区切ってハッシュの表を作り、新しいデータの中を1バイトずつずらしながら探します。ずらしたときに素早く計算し直せるハッシュを使います。表のためのメモリと、パッチを作る時間が増えます。

## 第30章

**1.** 正しい記録は世代5だけなので、世代5で起動します。次に書くのは世代6で、偶数なので位置0です。壊れた記録の上に書くことになり、正しい世代5は、書き終わるまで残ります。

**2.** 方針だけを示します。`InstallRecord`の`reserved0`を、「まだ確認されていない起動の回数」に使います。`update`は1を書き、`confirm`は0に戻します。`mount`は、0でなければ1増やして書き、3回を超えていたら、先に`roll_back`を呼びます。**回数を書くのは、マウントする前**です。マウントしてから書くと、マウントで落ちる版を数えられません。

0は「確認済み」の意味になるので、今までの記録もそのまま読めます。ただし、古いプログラムはこの欄を無視するため、形式の説明には書き加えます。

**3.** 記録に、アーカイブのIDを重ねる順に4個並べます。64バイトに入りきらないので、記録を大きくし、版を上げます。4個のIDを書いた小さなファイルを別に作り、記録には、そのファイルのハッシュだけを入れる方法もあります。こちらなら、数が増えても記録の形は変わりません。どちらでも、切り替わるのは1個の記録を書いた瞬間です。

## 第31章

**1.** v1→v3→v4の37です。v1→v2→v4は40です。

**2.** 第27章の`unused_ratio`を層ごとに求める代わりに、第26章の`hidden_bytes`を、全部の層の大きさの合計で割ります。その値が、指定した割合以下なら、何もせずに終わります。まとめ直すと、使われないデータはなくなりますが、アーカイブ全体を書き直す時間と、同じだけの空き容量が必要です。

**3.** 部品ごとに、別々に経路を選びます。本体と日本語音声は互いに独立しているので、それぞれの最短の合計が、全体の最短です。ただし、部品ごとに版が違う途中の状態を見せないよう、切り替えは全部の用意ができてから、まとめて行います。部品どうしに関係があるパッチを作り始めると、独立に選べなくなるので、避けます。

## 第32章

**1.** 1回です。1、2は外れ、次の1が当たり、3で2を捨て、2で1を捨て、最後の1は外れます。

**2.** `piece.cpp`では、`is_packed`のときだけキャッシュを使います。この条件に「または、読む範囲が4 KiB以下」を加え、`read_piece`では、無圧縮でもチャンク全体を読んでから、キャッシュに入れます。1回目は、必要な量より多く読むことになります。ウォームのベンチマークでは、OSのページキャッシュがすでに効いているので、差は小さいでしょう。どのくらいの読み方で得になるかは、`hot records`で測って決めます。

**3.** 場面の切り替えなど、フレームに余裕のある時に減らします。予算の値を変えるだけでは減らないので、変えた後の予算に収まるまで、古いものから捨てます。捨てる間はロックを持つので、大きく減らすなら、何回かに分けます。先に減らしてから、空いたメモリをほかに渡す順番も大切です。

## 第33章

**1.** 借りられません。30,000バイトには32 KiB、70,000バイトには128 KiBの場所を使います。128 KiBだけで、予算の100 KiBを超えています。合計が100,000バイトでも、使う場所の大きさで数えます。

**2.** 2のべき乗の間を4等分します。

`code/answers/ch33_size_classes.cpp`（抜粋）：

```cpp
// sizeが入る、いちばん小さい段階。4 KiBから始まる
struct SizeClass {
    std::size_t index;
    std::size_t capacity;
};

constexpr SizeClass size_class_of(std::size_t size) {
    constexpr std::size_t smallest = 4096;
    if (size <= smallest) {
        return {0, smallest};
    }
    const std::size_t base = std::bit_floor(size - 1);         // 1つ下の2のべき乗
    const std::size_t step = base / 4;                         // その間を4つに分ける
    const std::size_t steps = (size - base + step - 1) / step; // 1〜4
    const std::size_t doublings = static_cast<std::size_t>(std::bit_width(base / smallest)) - 1;
    return {doublings * 4 + steps, base + steps * step};
}
```

無駄は、最大で約半分だったのが、4 KiBを超える大きさでは2割までに減ります。代わりに種類が4倍になり、ちょうど同じ大きさのメモリが待っている見込みは下がります。

**3.** 先に返すと、必要なメモリは大きいほうの地図1枚分で済みます。その間、表示できるものがないので、読み込み画面が要ります。後で返すと、切り替えの直前まで古い地図を見せられ、失敗しても戻れます。その代わり、2枚分のメモリが要ります。両方に共通の素材を先に見つけ、残しておく方法は、どちらとも組み合わせられます。

## 第34章

**1.** 1回の読み込みが終わるまで、`submit`が待たされます。`poll`も同じロックを使うので、ゲームのフレームが、保存先の速さに引きずられます。動作は正しいままなので、テストでは見つかりません。

**2.** 方針だけを示します。`StreamerOptions`に上限を加え、`submit`でロックを取った後、待ち行列に入れる前に、`waiting_`の数を調べます。上限なら`over_budget`を返します。`++unnotified_`より前に返さないと、`wait_all`が、来ない知らせを待ち続けます。すでに開いているファイルは、`shared_ptr`なので、返るときに手放されます。

**3.** 完了のたびに、短くて、どのスレッドで行ってもよい処理をする場合です。たとえば、届いたデータを、音声の装置に渡す待ち行列に入れるだけなら、次のフレームまで待たせないほうが有利です。ゲームの状態を触る処理には向きません。

## 第35章

**1.** A（`canceled`）、B、D、Cです。Aは読んでいる最中なので、読み終わった時に知らせが届きます。BとDは同じ`urgent`で、どちらも期限がないので、先に頼んだBが先です。

**2.** 番号は頼んだ順に増えるので、最初と最後を覚えておけば足ります。

`code/answers/ch35_scope.cpp`（抜粋）：

```cpp
// firstからlastまでの番号。間に、ほかの目的の要求が混ざっていないときに使う
void cancel_all(hako::Streamer& streamer, hako::RequestId first, hako::RequestId last) {
    for (std::uint64_t id = first.value; id <= last.value; ++id) {
        streamer.cancel({id}); // もう終わっていれば、何も起こらない
    }
}
```

間に別の目的の要求が混ざるなら、番号を配列に取っておきます。

**3.** 完了の知らせを受け取るたびに、期限より遅れたかを調べ、一定の時間に起きた回数を数えます。1回で騒がず、続いたら、音楽の先読みの量を増やす、ほかの要求の優先度を下げる、といった対策をします。先に見るべき値は「期限までの余裕」です。余裕が減り始めた段階で動けば、途切れる前に間に合います。

## 第36章

**1.** 2回、合計18,000バイトです。最初の2つは、すき間が2,000バイトなのでまとめ、0から17,000までを読みます。30,000までのすき間は13,000バイトあるので、別に読みます。

**2.** `read_batch`で、読む範囲の大きさから、各部分の`stored_size`の合計を引いた値を足します。同じチャンクを2つの要求が使うと、合計のほうが大きくなることがあります。そのときは0とします。符号なしの引き算で、巨大な数にならないように気をつけます。

**3.** 頼まれたファイルの名前と時刻を、開発用のビルドで記録します。同じ場所を何度か遊び、「地図を切り替えてから、最初に頼まれた順」に並べます。先読みは、使う順とは限らないので除きます。遊ぶたびに順番が違うところは、多かった順にします。

## 第37章

**1.** 展開が先に詰まります。4個で毎秒2 GBしか進まないからです。`staging`を大きくしても、待っているデータが増えるだけで、全体は速くなりません。読み込みの速さが時々落ちるときの、つなぎにはなります。

**2.** `decode_added_.wait`と`staging_freed_.wait`の前後で時刻を取り、差を足します。どちらもロックを持っている場所なので、`stats_`に直接足せます。展開スレッドがよく待つなら、読み込みが足りません。I/Oスレッドがよく待つなら、展開が足りません。

**3.** 展開すると何倍にもなるデータが多く、読み込み先のメモリを、`Streamer`が用意する設計の場合です。本書では、読み込み先は、頼む側が先に用意します。そのため、展開後の量は、頼む側の`BufferPool`の予算で、すでに抑えられています。

## 第38章

**1.** 3個です。0.4、0.8ミリ秒の時点では予算の中なので次へ進み、1.2ミリ秒で止まります。10個なら、3、3、3、1で4フレームかかります。

**2.** 方針だけを示します。`notifying_`を2本に分け、`done_`から移すときに、優先度で振り分けます。知らせるのは、`urgent`の列が空になるまで、そちらからです。予算が小さいと、ふつうの完了がいつまでも進まないことがあるので、「急がない列からも、1フレームに1個は進める」といった決まりを加えます。

**3.** 0.5秒前に、次の部屋に必要なものを`normal`、期限0.5秒後で頼みます。もっと前から行き先の候補が分かるなら、候補を`prefetch`でキャッシュに入れます。扉に触れたら、残っている、見た目に欠かせないものだけを`urgent`に上げます。移る瞬間は暗転などで隠せるので、`poll`の予算をその間だけ増やします。

## 第39章

**1.** 結果は同じですが、1個が終わってから次を頼むので、時間は合計になります。まとめ読み（第36章）も、同時に待っている要求がないので働きません。

**2.** `await_suspend`で受け取った番号を、呼び出し側の変数に書きます。取り消した要求にも完了の知らせは届くので、止まっていた続きは、いつもどおり`poll`から進みます。

`code/answers/ch35_scope.cpp`（抜粋）：

```cpp
// ReadAwaiterと同じだが、番号をidに書く
class CancelableRead {
public:
    CancelableRead(hako::Streamer& streamer, const hako::ReadRequest& request, hako::RequestId& id)
        : streamer_(streamer), request_(request), id_(id) {}
    bool await_ready() const noexcept { return false; }
    bool await_suspend(std::coroutine_handle<> waiter) {
        waiter_ = waiter;
        request_.user = this;
        request_.on_complete = [](void* user, const hako::ReadResult& result) {
            auto& self = *static_cast<CancelableRead*>(user);
            self.bytes_ = result.bytes;
            self.id_ = {}; // もう取り消せない
            self.waiter_.resume();
        };
        const auto id = streamer_.submit(request_);
        if (!id) {
            bytes_ = hako::fail(id.error());
            return false;
        }
        id_ = *id;
        return true;
    }
    hako::Result<std::size_t> await_resume() const { return bytes_; }

private:
    hako::Streamer& streamer_;
    hako::ReadRequest request_;
    hako::RequestId& id_; // 待っている間、呼び出し側が生かしておく
    std::coroutine_handle<> waiter_ = nullptr;
    hako::Result<std::size_t> bytes_ = std::size_t{0};
};
```

**3.** コルーチンを、途中で壊してはいけません。`Streamer`が、その中のメモリに書いている最中かもしれないからです。「やめる」という印を立て、出した要求を全部`cancel`します。`load_level`は、`co_await`から戻るたびに印を見て、立っていれば片付けて終わります。`TaskGroup`の数が0になったら、読み込み先のメモリを返します。新しい地図の読み込みは、それを待たずに始められます。ただし、メモリの予算は、しばらく両方が使います。

## 第40章

**1.** `block_count`の最大は2³² − 1なので、16 TiBより4 KiBだけ小さい、17,592,186,040,320バイトです。

**2.** マウントで両方を読み、片方だけが正しければ、正しいほうの内容を、壊れたほうに書きます。安全なのは、**正しいほうが保存先に届いていると分かっている時**です。この章のスーパーブロックは作った後に変わらないので、マウントのたびに直しても構いません。両方を続けて書き換えるような設計なら、間に`flush`を入れます。書き込み中に、読み取り専用で開いている場合もあるので、`mount`とは別の操作にするほうが扱いやすくなります。

**3.** 例を挙げます。設定が1個で1 KiB、遊んだ記録が1個で64 KiB、セーブの枠が3つあり、1枠に3世代、1世代が10ファイルで1 MiBとします。合計は約9 MiBです。書き換えの途中は、新しい1世代が余分に要るので、10 MiB。管理情報と、将来の増加のために倍を見て、20 MiB、5,120ブロックとします。

## 第41章

**1.** `ff 13 f0 ff`です。0〜7で`ff`、8と9と12で`13`、20〜23で`f0`、24〜31で`ff`になります。4個は13〜16です。10と11の空きは2個しかないので、見送ります。

**2.** `for_each_free`で空きを全部見て、`count`以上で最も短いものを選びます。1つもなければ、最も長いものを使います。大きな空きは残りやすくなりますが、選んだ後に、使いにくい1個や2個の空きが残りやすくもなります。毎回、最後まで調べる時間もかかります。どちらがよいかは、実際のセーブの並びで比べないと分かりません。

**3.** 使っているブロックが、空きのままになっていることがあります。次に割り当てると、まだ使っている中身を上書きします。inode表から全部のエクステントを集めれば、ビットマップは作り直せます。異常終了したことが分かるように、始めに「使用中」の印を付け、正しく終わったら消します。印が残っていたら、作り直してから使います。

## 第42章

**1.** `extent_count`は2、`size`は20,000です。5ブロックは20,480バイトなので、480バイトが余ります。

**2.** 印は`kind`に置き、「中身を持つファイル」という新しい値を加えます。中身は、`extents`と`overflow`を合わせた108バイトに入ります。`extents`を読む全部の場所で、先に`kind`を調べます。知らない`kind`を読む古いプログラムのために、版も上げます。

**3.** 追記のたびに、それまでの全部を新しい場所へ書き直すことになります。1 MiBの記録に100バイト足すだけで、1 MiBを書きます。追記では、新しいブロックだけを割り当て、エクステントを足し、`size`を増やします。最後のブロックの余りに書き足すときは、確定前の内容を壊さないように、そのブロックだけを写して新しい場所に置きます。中身のCRCは、前の値から続きを計算できます。

## 第43章

**1.** 1ブロックに32個入るので、4ブロックです。128個分のうち、28個が空きです。

**2.** 比べる条件に`name_length`を先に加えます。`std::string_view`の`==`は、もともと長さを先に比べるので、大きな差は出ないでしょう。`reserved`に名前のハッシュの16ビットを入れれば、同じ長さの名前の多くも、文字を比べる前に除けます。ただし、これまでに作ったイメージでは0なので、版を上げるか、0のときは今までどおり比べます。

**3.** 項目を加える直前、つまり`add_entry`の前です。ディレクトリの全部の名前と、大文字と小文字を区別せずに比べます。名前の変更でも同じ検査が要ります。このときは、変える前の自分自身を除かないと、`Save`から`save`への変更ができません。

## 第44章

**1.** 8ブロックなら置き換えられます。12ブロックはできません。古い中身を解放するのは、新しい中身を書いた後だからです。古い8ブロックは、この操作の中では使えません。

**2.** 第49章で作ります。変更をメモリの上にためておき、中身を先に、ディレクトリを後に消していきます。途中で失敗したら、ためた変更を捨てるだけです。確定するまで、保存先の内容は変わりません。

**3.** ビットマップだけを書いて止まると、どこからも指されない「使用中」のブロックができます。無駄になるだけです。inode表まで書いて止まると、置き換えなら新しい中身が見えます。新しいファイルなら、名前のないinodeが残ります。削除では危険です。ビットマップだけが先に届くと、まだ見えているファイルのブロックが空きになり、次の書き込みで上書きされます。

作るときは中身から名前へ、消すときは名前から中身へ、という順番にすれば、1回の操作の問題は「無駄が残る」だけにできます。ただし、書いた順に届く保証はないので、間に`flush`が要ります。名前の変更のように、2か所を同時に変える操作は、順番だけでは守れません。

## 第45章

**1.** Aは必ず残ります。BとCは、それぞれ残るか残らないかなので、「A」「AとB」「AとC」「AとBとC」の4通りです。

**2.** 切り替え記録を書く処理に、全部の位置の電源断を試しました。1個の記録の途中で切れる場合も含めています。

`code/answers/ch45_install_crash.cpp`（抜粋）：

```cpp
HAKO_TEST("answer 45-2: the record always names the old or the new version") {
    hako::MemoryDevice start;
    CHECK(start.resize(hako::install_file_size).has_value());
    hako::InstallRecord record{};
    record.generation = 1;
    record.current = {1, 1};
    CHECK(hako::write_install_record(start, record).has_value());
    const std::vector<std::byte> image(start.bytes().begin(), start.bytes().end());

    int old_version = 0;
    int new_version = 0;
    for (std::uint64_t position = 1; position <= 3; ++position) { // 書き込み、flush、その後
        hako::FaultInjectionDevice device(image);
        device.crash_after(position);
        record.generation = 2;
        record.current = {2, 2};
        const bool finished = hako::write_install_record(device, record).has_value();
        for (std::uint64_t seed = 0; seed < 100; ++seed) {
            hako::MemoryDevice after(device.after_power_loss(seed, 16)); // 記録の途中でも切れる
            const auto found = hako::read_install_record(after);
            REQUIRE(found.has_value());
            const bool is_new = found->current == hako::Hash128{2, 2};
            CHECK(is_new || found->current == (hako::Hash128{1, 1}));
            CHECK(is_new || !finished); // 成功を返した後なら、必ず新しい版
            ++(is_new ? new_version : old_version);
        }
    }
    CHECK(old_version > 0);
    CHECK(new_version > 0);
}
```

どの場合も、前の版か新しい版のどちらかを読めました。`install`全体では、新しいアーカイブの`flush`が終わってから記録を書くので、記録が新しくなった時には、アーカイブも届いています。ただし、これは記録の書き込みだけのテストです。ファイルを作ることや名前の変更は、`BlockDevice`の外の操作なので、含まれていません。

**3.** `FaultInjectionDevice`の`flush`で、書き込みを「届いた」ことにせず、成功だけを返します。その上では、どの順番で書いても守られません。書いた順に届くことを約束する方法が、ほかにないからです。できるのは、被害を小さくすることです。世代を残し、CRCで壊れたものを見分け、しばらく前に書いた古い世代に戻れるようにします。

## 第46章

**1.** 5回、36 KiBです。ジャーナルに、ヘッダーと4ブロックを1回で書きます。これが20 KiBです。続いて、本来の場所に4回、16 KiBを書きます。

**2.** WSL2のGCCで、`flush`を1つずつ消して動かしました。

手順2の`flush`を消すと、置き換えと新規作成で、`wrong`が現れました。

```text
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1200 |  512 |  606 |           0 |    82 |            0
create    |   1600 |  552 | 1004 |           0 |    44 |            0
remove    |   1200 |  330 |  870 |           0 |     0 |            0
rename    |   1600 |  356 | 1244 |           0 |     0 |            0
```

名前だけが確定し、中身のブロックが届いていないためです。中身を書かない削除と名前の変更は、壊れませんでした。

手順4の`flush`を消すと、もっと多くの操作が壊れました。

```text
operation |  tries |  old |  new | unmountable | wrong | breaks later
replace   |   1200 |  876 |  264 |           0 |     0 |           60
create    |   1600 | 1291 |  220 |          63 |     0 |           26
remove    |   1200 |  663 |  317 |         102 |     0 |          118
rename    |   1600 | 1119 |  206 |         126 |   149 |            0
```

ジャーナルが届く前に、本来の場所が一部だけ書き換わるためです。リカバリーに使う記録がないので、直せません。

**3.** inodeに置きます。中身を書くときに計算し、inodeと一緒に確定します。調べるのは、読み込んだ時です。毎回が重ければ、ゲームを始める時に、セーブの一覧を見せる前に1回だけ調べます。第49章では、この方法を使います。

## 第47章

**1.** 80の1個だけです。66と67は、すでに同じ内容なので書きません。

**2.** 第53章の`hako-stress`が、その1つの形です。`--seed`で始まりを、`--count`で回数を指定し、失敗したら、繰り返すためのコマンドを表示します。何回目の電源断だったかは、`crash_after`に渡した値を、失敗の表示に加えれば分かります。

**3.** 始められます。変更後の内容はジャーナルを読んだ時点でメモリにあるので、読み込みでは、保存先よりそちらを優先します。気をつけるのは、**次の確定が、同じジャーナルの場所を上書きする**ことです。その前に、適用と`flush`を終わらせます。実際には、この本のジャーナルは小さく、リカバリーは短いので、複雑にする価値があるかを先に測ります。

## 第48章

**1.** 使っているブロック90〜92が、新しいファイルに割り当てられることがあります。すると、元のファイルの中身が上書きされます。書く前に、イメージの写しを作ります。そして、読めるファイルを全部取り出し、新しいイメージに書き直します。

**2.** 方針だけを示します。`check_save`が、inode表から集めた使用中のブロックを、結果に含めるようにします。報告が、ビットマップの違いだけなら、その内容で新しいビットマップを作ります。書くのは、`SaveVolume`の変更としてです。`commit`を通せば、途中で電源が落ちても、前か後のどちらかになります。同じブロックを2つのファイルが使っているときは、直しません。どちらが正しいか、決められないからです。

**3.** 役に立つのは、問題の一覧、ファイルとブロックの数、形式の版、ゲームの版、OSの種類です。含めないほうがよいのは、中身と、遊ぶ人が付けた名前です。`hako-fsck`の問題の表示にはファイルのパスが入ることがあるので、送る前に、内容を見せて同意を得ます。イメージのファイルのパスには、コンピューターの利用者の名前が入ることがあるので、除きます。

## 第49章

**1.** 9です。2回の成功で、残っているのは9、8、7になります。新しいほうから調べ、9が正しければ、8が壊れていても関係ありません。

**2.** 別のディレクトリを使うだけです。

`code/answers/ch49_two_kinds.cpp`（抜粋）：

```cpp
// 別のディレクトリを使えば、互いに押し出さない
class GameSaves {
public:
    explicit GameSaves(hako::SaveFs& fs)
        : automatic_(fs, hako::VPath::parse("slot1/auto").value(), 3),
          manual_(fs, hako::VPath::parse("slot1/manual").value(), 10) {}
    hako::SaveSlot& automatic() { return automatic_; }
    hako::SaveSlot& manual() { return manual_; }

private:
    hako::SaveSlot automatic_;
    hako::SaveSlot manual_;
};
```

手動のセーブにも上限はあります。上限に達したら黙って消さずに、どれを消すかを選んでもらうほうが親切です。

**3.** セーブを頼まれたフレームの中で、保存する値だけを、別のメモリにコピーします。ゲームの世界全体ではなく、`SaveItem`にするバイト列まで作ってしまえば、別のスレッドは、それを書くだけです。`SaveFs`を触るのは、そのスレッドだけにします。前のセーブが終わらないうちに次を頼まれたら、待っているものを、新しい内容に置き換えます。

## 第50章

**1.** Aに、世代7として書きます。書きかけの世代7は正しく読めないので、最新は世代6のままです。次は、世代6のないほうに書きます。

**2.** 番号を続けて増やし、起動時に、番号の大きいほうの半分を選びます。

`code/answers/ch50_compact_log.cpp`（抜粋）：

```cpp
    hako::Status save(std::string_view text) {
        const std::uint64_t size = sizeof(LogRecord) + text.size();
        if (size > half_size()) {
            return hako::fail(hako::Error::no_space);
        }
        const bool full = end_ + size > (half_ + 1) * half_size();
        // もう半分の先頭から書く。今の半分には触らないので、途中で落ちても残る
        const int half = full ? 1 - half_ : half_;
        const std::uint64_t at = full ? half * half_size() : end_;
        LogRecord record{static_cast<std::uint32_t>(text.size()), 0, sequence_ + 1};
        record.crc = crc_of(record, std::as_bytes(std::span(text)));
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        std::memcpy(bytes.data(), &record, sizeof(record));
        std::memcpy(bytes.data() + sizeof(record), text.data(), text.size());
        HAKO_TRY(device_.write_at(at, bytes));
        HAKO_TRY(device_.flush());
        half_ = half;
        end_ = at + size;
        ++sequence_;
        value = text;
        return {};
    }
```

反対側に最初の記録が届くまで、今の半分は変えません。反対側には、前に使ったときの記録が残っています。先頭から番号が1ずつ増えているところまでを読むので、古い残りとは区別できます。60回の保存の、書き込みの前後で電源を落とすテストで、毎回、前か後の内容を読めました。

**3.** たとえば、設定だけの小さなゲームなら、2つの場所に交互に書く方法で足ります。弱点は、いつも全体を書き直すことですが、数KiBなら問題になりません。ファイルが多く、一部だけが変わるゲームなら、`SaveFs`が合います。弱点は複雑さなので、第53章のようなテストを、作っている間ずっと動かします。

## 第51章

**1.** 1つは、ファイルの名前がなくなり、開けないことです。もう1つは、同じ名前の古いファイルを新しいもので置き換えたとき、古いほうが見えることです。どちらも、名前を持っているのがディレクトリだからです。

**2.** 容量が足りないとき、`resize`が`no_space`を返すようになります。以後の、その範囲への`write_at`は、場所がないことでは失敗しにくくなります。更新を始める前に「空きが足りない」と言えるので、親切です。`posix_fallocate`は`errno`を使わず、戻り値でエラーを返す点に注意します。小さくするときは、これまでどおり`ftruncate`です。

**3.** 決める前に調べるのは、ファイルの途中を書き換えられるか、書き終わりを確かめる方法があるか、途中で電源が切れたときに何を約束するか、の3つです。途中を書き換えられて、`flush`に当たるものがあれば、`BlockDevice`にできます。OSが「まとめて全部か、何もなしか」を約束しているなら、`SaveFs`を重ねる必要はありません。ゲームからは`SaveSlot`だけを見せ、その下を環境ごとに取り替えます。

## 第52章

**1.** 1つは、配布量とインストール容量が減ることです。もう1つは、ページキャッシュにないとき、保存先から読む量が減ることです。この章の測定はウォームなので、2つ目は表に現れません。遅い保存先ほど、差が出ます。

**2.** 予想だけを書きます。各ファイルを1回ずつ、全体を読む測定なら、当たりはほとんどないので、変わらないか、わずかに遅くなるはずです。`unpack_piece`は、チャンクの全体を読むときにはキャッシュに入れません。変わるとすれば、同じチャンクの一部を何度も読む測定です。それを見るには、`hot records`のほうが向いています。

**3.** 総合ベンチマークから始めます。実際に遅い場面で、読み込みと展開と、その後の処理に、それぞれ何割かかっているかを見ます。原因の部分が分かったら、そこだけのベンチマークを作り、直しながら何度も測ります。最後に総合に戻り、遊ぶ人にとって速くなったかを確かめます。

## 第53章

**1.** 足りません。乱数の使い方が変わると、シード731は、もう同じ操作を表さないかもしれません。まず、失敗した状況を、乱数を使わない小さなテストに書き直します。それが直す前のコードで失敗し、直した後に成功することを確かめます。その後、別のシードも含めて、長く回します。

**2.** 読み込みが失敗したら、`mount`は`io`を返し、何も書き換えません。`check_save`も`io`を返します。**読めなかったことを、「壊れている」と報告してはいけません。** 一時的な失敗かもしれないからです。書き込みの途中の読み込みが失敗した操作は、変更を捨てます。確定の前なら、もう一度試せます。確定の途中の失敗は、結果が分からないので、マウントし直します。

**3.** たとえば持ち物です。手本は`std::map<名前, 個数>`にします。本物に、足す、使う、並べ替える、セーブして読み直す、をでたらめな順に行い、手本にも同じ操作をします。1回ごとに、全部の個数を比べます。手本は遅くてもよいので、間違えようのない形にします。

## 第54章

**1.** 前回までに書いた、組み立て途中のアーカイブが残っています。更新は、その中の正しい断片を使い、足りない断片だけを受け取ります。切り替え記録は最後に書くので、更新が終わるまでは、前の版で遊べます。

**2.** 1回の失敗では、何も伝えません。少し待って、何度か読み直します。続けて失敗したら、「更新を受け取れませんでした。今の版で遊べます」と伝え、遊び始められるようにします。次に試したとき、受け取り済みの分は無駄になりません。伝えるときは、エラーの番号より、遊べるかどうかを先に書きます。

**3.** 今いる部屋から1歩で行ける部屋を、全部候補にします。向いている方向の部屋を`normal`、ほかを`background`で読みます。扉に近づいたら、その部屋を`urgent`に上げ、反対側の部屋で待っている要求を取り消します。読み終えた部屋は、メモリの予算に余裕がある限り残し、足りなくなったら、今いる部屋から遠く、最後に使ったのが古い順に捨てます。引き返すことは多いので、離れた瞬間には捨てません。
