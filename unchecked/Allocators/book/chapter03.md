# 第3章 メモリの基礎知識

[← 前章：開発環境の構築](chapter02.md) ｜ [目次へ戻る](README.md) ｜ [次章：アロケータ共通インターフェースの設計 →](chapter04.md)

アロケータは、OS と CPU の上に作る小さなメモリ管理システムです。土台の仕組みを知らないと、なぜその設計が速いのか、なぜその書き方が未定義動作になるのかが理解できません。本章では、アロケータを作るのに必要な知識を整理します。

最後の3.7節では、本章の内容を**学習テスト**と**学習ベンチマーク**で実際に確かめます。学習テストとは、ライブラリではなく、OS や言語の性質を確かめるためのテストです。本に書いてあることを信じるだけでなく、自分の環境で動かして確かめる習慣をつけましょう。

## 3.1 仮想メモリ、ページ、予約（reserve）とコミット（commit）

### 仮想アドレスと物理メモリ

プログラムが扱うアドレス（ポインタの値）は、物理メモリ（DRAM）の番地そのものではありません。OS と CPU が管理する**仮想アドレス**です。CPU は、仮想アドレスを**ページテーブル**という表を使って物理アドレスに変換してから、メモリにアクセスします。

変換は**ページ**という単位で行われます。x64 の Windows では、ページの大きさは通常 4KB です。

```mermaid
flowchart LR
    subgraph V["仮想アドレス空間（プロセスごと）"]
        P0["ページ 0"]
        P1["ページ 1"]
        P2["ページ 2（予約のみ）"]
        P3["ページ 3"]
    end
    subgraph M["物理メモリ"]
        F0["物理ページ A"]
        F1["物理ページ B"]
        F2["物理ページ C"]
    end
    P0 --> F1
    P1 --> F2
    P3 --> F0
```

仮想メモリのおかげで、次のことができます。

- 各プロセスが、他のプロセスと重ならない広いアドレス空間を持てる（x64 のユーザー空間は 128TB）
- 連続した仮想アドレスを、ばらばらの物理メモリに対応させられる
- アドレス空間だけを先に確保し、物理メモリは後から必要な分だけ割り当てられる

最後の性質が、本書のアロケータ設計の鍵になります。

### ページの3つの状態

Windows では、仮想アドレス空間の各ページは次の3つの状態のどれかにあります。

| 状態 | 意味 | アクセスすると |
|---|---|---|
| **フリー**（`MEM_FREE`） | 誰も使っていない | アクセス違反 |
| **予約**（`MEM_RESERVE`） | アドレス空間だけを確保した。物理メモリはない | アクセス違反 |
| **コミット**（`MEM_COMMIT`） | 物理メモリ（またはページファイル）の裏付けがある | 読み書きできる |

**予約**は「このアドレスの範囲は自分が使う」と宣言するだけの操作です。物理メモリを消費しないので、何 GB でも予約できます。

**コミット**は、予約した範囲に物理メモリの裏付けを与える操作です。コミットしたメモリの合計は、システムの「コミット済みメモリ」として数えられます。

実は、コミットした時点でもまだ物理メモリのページは割り当てられていません。そのページに**初めて触れたとき**にページフォールトが起き、OS がその場で物理ページを割り当てて 0 で埋めます。これを**ファーストタッチ**と呼びます。ファーストタッチのコストは1ページあたり数百ナノ秒から数マイクロ秒と、通常のメモリアクセスより2〜3桁も大きくなります（3.7節で測ります）。

### 予約は大きく、コミットは必要な分だけ

この性質を使うと、次のような設計ができます。

1. 起動時に、必要になりうる最大量のアドレス空間を**予約**する（例：8GB）
2. 実際に使う分だけを**コミット**する
3. 使い終わった部分は**デコミット**して物理メモリを返す。アドレス空間は予約したまま残す

アドレスが連続したまま伸び縮みできるので、「配列が大きくなったら別の場所にコピーし直す」という処理が要りません。また、予約した範囲のアドレスは変わらないので、ポインタが無効になりません。本書の `VirtualMemory` と `MemoryArena`（[第5章](chapter05.md)）は、この考え方で作ります。

## 3.2 Windows のメモリ API

本書で使う Windows のメモリ API は次のとおりです。

| 関数 | 用途 |
|---|---|
| `VirtualAlloc(addr, size, MEM_RESERVE, PAGE_NOACCESS)` | アドレス空間を予約する |
| `VirtualAlloc(addr, size, MEM_COMMIT, PAGE_READWRITE)` | 予約した範囲をコミットする |
| `VirtualFree(addr, size, MEM_DECOMMIT)` | デコミットする（予約は残る） |
| `VirtualFree(addr, 0, MEM_RELEASE)` | 予約ごと解放する。サイズは必ず 0 |
| `VirtualProtect(addr, size, newProtect, &oldProtect)` | ページの保護属性を変える |
| `VirtualQuery(addr, &info, sizeof(info))` | ページの状態を調べる |
| `GetSystemInfo(&info)` | ページサイズと予約の単位を調べる |

注意すべき点がいくつかあります。

- **予約の単位は 64KB。** 予約の先頭アドレスは**アロケーション粒度**（`dwAllocationGranularity`、64KB）の倍数になります。4KB だけを予約しても、残りの 60KB のアドレス空間は使えなくなります。小さな予約をたくさん作るのは無駄です。
- **コミットの単位はページ（4KB）。** 範囲がページの途中から始まっても、そのページ全体がコミットされます。
- **`MEM_RELEASE` は予約の全体を一度に解放する。** 予約の一部だけを解放することはできません。一部を返したいときは `MEM_DECOMMIT` を使います。

### 保護属性

`VirtualProtect` でページの保護属性を変えられます。

| 属性 | 意味 |
|---|---|
| `PAGE_READWRITE` | 読み書きできる |
| `PAGE_READONLY` | 読むだけ。書くとアクセス違反 |
| `PAGE_NOACCESS` | 読むことも書くこともできない |

アクセスできないページを領域の境界に置くと、バッファオーバーランをその場で検出できます。これが[第1章](chapter01.md)で触れた**ガードページ**です。実は、予約だけしてコミットしていないページは、それだけでガードページとして働きます。[第5章](chapter05.md)ではこの性質を使います。

### ラージページ

通常の 4KB のページの代わりに、2MB の**ラージページ**を使うこともできます（`MEM_LARGE_PAGES`）。ページの数が 512 分の 1 になるので、後述する TLB のミスが大きく減り、メモリを広く使うプログラムが速くなります。ゲーム機ではラージページの利用が一般的です。

ただし Windows では、ラージページを使うためにユーザーに「メモリ内のページのロック」という特権が必要で、また物理メモリが断片化していると確保に失敗します。予約とコミットを分けることもできません。そのため本書では通常のページを使い、ラージページは発展的な話題として扱います。

## 3.3 アライメントの基礎

### アライメントとは

**アライメント**とは、「データを置くアドレスが、ある数の倍数でなければならない」という制約です。たとえば `int` のアライメントは 4 なので、`int` は 4 の倍数のアドレスに置く必要があります。

C++ では `alignof` で型のアライメントを調べ、`alignas` で指定できます。

```cpp
static_assert(alignof(int) == 4);
static_assert(alignof(double) == 8);

struct alignas(64) CacheAligned { int value; }; // 64 バイト境界に置く
```

アライメントを守らないとどうなるでしょうか。x64 の CPU は、ほとんどの命令でアライメントが合っていないアクセスも処理できますが、キャッシュラインをまたぐと遅くなります。SSE / AVX の一部の命令はアライメントが合っていないとクラッシュします。また C++ の規格上、アライメントが合っていないポインタでオブジェクトにアクセスするのは**未定義動作**です。コンパイラはアライメントが守られている前提で最適化するので、「たまたま動く」コードが最適化で壊れることがあります。

**アロケータは、要求されたアライメントを必ず守らなければなりません。** これがアロケータの最も基本的な契約です。

### 2のべき乗のアライメントとビット演算

C++ のアライメントは必ず 2 のべき乗（1, 2, 4, 8, 16, …）です。そのため、アドレスをアライメントの倍数に切り上げる計算を、割り算を使わずにビット演算で書けます。

```cpp
// align は 2 のべき乗であること
std::size_t AlignUp(std::size_t value, std::size_t align)
{
    return (value + (align - 1)) & ~(align - 1);
}
```

`align - 1` は下位のビットがすべて 1 のマスクです（16 なら `0b1111`）。`value` にマスクを足してから下位のビットを 0 にすると、切り上げになります。

```text
value = 17 = 0b0001'0001, align = 16
  17 + 15 = 32 = 0b0010'0000
  ~15       =    0b...1'0000
  32 & ~15  = 32
```

この関数は[第4章](chapter04.md)でライブラリに正式に実装します。

### `max_align_t` と `new` のアライメント

`std::max_align_t` は「すべてのスカラー型のアライメントの最大値」を表す型です。MSVC では `alignof(std::max_align_t)` は **8** です。しかし、`operator new` や `malloc` が返すメモリは **16** バイト境界にそろっています。この値は `__STDCPP_DEFAULT_NEW_ALIGNMENT__` で調べられます。

本書のアロケータでは、アライメントを指定しないときの既定値を `malloc` と同じ 16 にします。SSE の `__m128` などを特別な指定なしに置けるようにするためです。

### 構造体の詰め物（パディング）

構造体のメンバは、それぞれのアライメントを守るように並べられ、隙間に**詰め物**（パディング）が入ります。メンバの順番を変えるだけで、構造体の大きさが変わります。

```cpp
struct Bad  { char a; int b; char c; }; // 12 バイト
struct Good { int b; char a; char c; }; //  8 バイト
```

アロケータの内部で使うヘッダ（ブロックの大きさなどを記録する小さな構造体）では、この詰め物が無駄なメモリになります。大きいメンバから順に並べるのが基本です。

## 3.4 キャッシュとキャッシュライン、TLB、データ局所性

### メモリ階層

CPU とメインメモリ（DRAM）の速さには、大きな差があります。その差を埋めるために、CPU は小さく速い**キャッシュ**を何段も持っています。おおよその値は次のとおりです。

| 場所 | 大きさ（例） | アクセスにかかる時間 |
|---|---|---|
| レジスタ | ― | 0 サイクル |
| L1 キャッシュ | 48KB（コアごと） | 約 4〜5 サイクル（約 1ns） |
| L2 キャッシュ | 1.25MB（コアごと） | 約 15 サイクル（約 4ns） |
| L3 キャッシュ | 30MB（全コアで共有） | 約 40〜70 サイクル（約 15ns） |
| メインメモリ | 数十 GB | 約 200〜400 サイクル（約 80〜100ns） |

キャッシュに必要なデータがあれば数ナノ秒、なければ 100 ナノ秒近く待たされます。**ゲームの処理速度の多くは、計算の量ではなく、キャッシュミスの数で決まります。**

### キャッシュライン

キャッシュとメモリの間のデータは、**キャッシュライン**という単位（x64 では 64 バイト）でやりとりされます。1 バイトだけ読んでも、そのバイトを含む 64 バイトがまとめて運ばれます。C++17 からは、この大きさを `std::hardware_destructive_interference_size` で取得できます。

アロケータ設計への影響は次のとおりです。

- **一緒に使うデータは近くに置く。** 同じキャッシュラインにあれば、1回のミスでまとめて読める（空間的局所性）
- **ヘッダとデータを近づける。** ブロックの管理情報がデータと離れていると、確保のたびにキャッシュミスが2回起きる
- **スレッドごとのデータは別のキャッシュラインに置く。** 別々のスレッドが同じキャッシュラインに書き込むと、キャッシュラインの奪い合い（**フォールスシェアリング**）が起きて極端に遅くなる（[第17章](chapter17.md)）

### ハードウェアプリフェッチ

CPU は、メモリへのアクセスが規則的（連続したアドレスを順に読むなど）だと、次に読むデータを予測して先にキャッシュに読み込みます。これを**ハードウェアプリフェッチ**といいます。

リニアアロケータやプールアロケータで確保したオブジェクトは、確保した順にメモリ上に並びます。それを順に処理すれば、プリフェッチが効いて非常に速く処理できます。逆に、汎用アロケータで確保したオブジェクトはメモリ上に散らばりやすく、プリフェッチが効きません。**アロケータの選び方は、確保の速さだけでなく、確保した後のデータを処理する速さにも影響します。**

### TLB

仮想アドレスを物理アドレスに変換するたびにページテーブルを読んでいては遅すぎるので、CPU は変換結果を **TLB**（Translation Lookaside Buffer）というキャッシュに保存しています。TLB に載るのは数千ページ分程度です。4KB のページなら、合計で数 MB から十数 MB の範囲しかカバーできません。それより広い範囲に散らばったデータに触ると、TLB ミスが起き、ページテーブルを読むための追加のメモリアクセスが発生します。

関連するデータを狭い範囲に集めるアロケータは、キャッシュだけでなく TLB にも優しいということです。

## 3.5 断片化：内部断片化と外部断片化

### 内部断片化

**内部断片化**は、確保したブロックの中に使われない部分ができることです。

```text
要求: 20 バイト
確保: [ 20 バイト使用 | 12 バイト未使用 ] ← 32 バイトのブロック
```

原因は次のようなものです。

- アライメントのための詰め物
- アロケータがサイズを切り上げる（サイズクラスやバディアロケータでは、決まった大きさのブロックしか作らない）
- ブロックの管理情報（ヘッダ）

### 外部断片化

**外部断片化**は、空き領域の合計は十分なのに、空き領域が細切れになっていて、大きなブロックを確保できないことです。

```text
[使用][空き 8KB][使用][空き 8KB][使用][空き 8KB][使用]
→ 空きの合計は 24KB。しかし 16KB を確保できない
```

外部断片化は、大きさと寿命がばらばらな確保と解放を繰り返すと起きます。汎用アロケータが長時間の実行で苦しむのは、主にこの外部断片化です。

### 断片化への対策

本書で作るアロケータは、それぞれ違う方法で断片化に対処します。

| 対策 | 方法 | アロケータ |
|---|---|---|
| 解放の順番を制限する | まとめて解放、LIFO 順に解放 | リニア、スタック、フレーム |
| 大きさをそろえる | 同じ大きさのブロックだけを扱う | プール、サイズクラス |
| 空きブロックをくっつける | 隣り合う空きブロックを結合する | フリーリスト、TLSF、バディ |
| 寿命で分ける | 寿命が同じものを同じ領域に置く | アリーナの分割 |
| 詰め直す | 使用中のブロックを移動して空きを集める | 再配置可能ヒープ |

内部断片化と外部断片化はトレードオフの関係にあることが多いです。大きさを切り上げる（内部断片化を許す）と、ブロックの大きさがそろって外部断片化が減ります。

## 3.6 C++ のオブジェクト生存期間

アロケータが返すのは「型のない、ただのメモリ（バイト列）」です。そこに C++ のオブジェクトを作るには、言語のルールに従う必要があります。このルールを知らないと、普段は動くのに最適化を有効にすると壊れるコードを書いてしまいます。

### メモリの確保とオブジェクトの構築は別

`new T(args)` は、実は2つの処理をしています。

1. `operator new(sizeof(T))` でメモリを確保する
2. そのメモリの上で `T` のコンストラクタを呼ぶ

`delete p` も同じく、デストラクタを呼んでから `operator delete` でメモリを解放します。独自のアロケータを使うときは、この2つを自分で分けて行います。

```cpp
void* memory = allocator.Allocate(sizeof(T), alignof(T)); // 1. 確保
T* object = std::construct_at(static_cast<T*>(memory), args...); // 2. 構築
// ...
std::destroy_at(object);          // 3. 破棄
allocator.Deallocate(memory);     // 4. 解放
```

### placement new と `std::construct_at`

確保済みのメモリの上でコンストラクタを呼ぶ方法は2つあります。

```cpp
T* a = ::new (memory) T(args...);                         // placement new
T* b = std::construct_at(static_cast<T*>(memory), args...); // C++20
```

`std::construct_at` は、`constexpr` の文脈でも使える点と、意図が読みやすい点で優れています。本書では基本的に `std::construct_at` と `std::destroy_at` を使います。placement new の前に `::` を付けるのは、クラスが独自の `operator new` を定義していても、グローバルな placement new を確実に呼ぶためです。

### `std::launder`

あるメモリ上のオブジェクトを破棄して、同じ場所に新しいオブジェクトを作ったとします。このとき、**元のメモリのアドレスから作ったポインタ**で新しいオブジェクトに触るには、`std::launder` を通す必要があります。

```cpp
alignas(T) std::byte storage[sizeof(T)];
::new (storage) T(1);
// ...破棄して作り直す...
::new (storage) T(2);
T* p = std::launder(reinterpret_cast<T*>(storage)); // launder が必要
```

コンパイラは「このポインタが指すオブジェクトは変わっていない」と仮定して最適化することがあります（`const` メンバの値をキャッシュするなど）。`std::launder` は、その仮定を捨てさせる印です。placement new や `std::construct_at` が**返したポインタ**をそのまま使う場合は、`std::launder` は要りません。アロケータの利用者は、基本的に返されたポインタを使うようにしましょう。

### `std::start_lifetime_as`（C++23）

ファイルから読み込んだバイト列を、そのまま構造体として扱いたいことがあります。ゲームのアセットのロードでは定番の処理です。

```cpp
const std::byte* bytes = LoadFile("mesh.bin");
auto* header = reinterpret_cast<const MeshHeader*>(bytes); // 規格上は未定義動作
```

C++ の規格では、そのメモリに `MeshHeader` のオブジェクトは「作られていない」ので、このアクセスは厳密には未定義動作です。これまでは `std::memcpy` で一度コピーするのが正しい書き方でしたが、大きなデータでは無駄なコストです。

C++23 では `std::start_lifetime_as<T>(p)` が追加されました。これは「このバイト列の上で、中身をそのまま使って `T` のオブジェクトの生存期間を開始する」ことを表します。コピーは発生しません。対象はトリビアルにコピーできる型（暗黙の生存期間を持つ型）に限られます。

```cpp
const auto* header = std::start_lifetime_as<MeshHeader>(bytes); // OK（C++23）
```

## 3.7 学習テストと学習ベンチマークで確かめる

ここまでの内容を、実際に動かして確かめます。学習テストは `Tests/Learning/`、学習ベンチマークは `Benchmarks/Learning/` に置きます。

### 学習テスト

**`Tests/Learning/MemoryBasicsTests.cpp`**（新規）

```cpp
// 第3章の学習テスト。
// ライブラリのテストではなく、OS と C++ のメモリの性質を実際に確かめるためのテスト。

#include <gtest/gtest.h>

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

namespace {

// アドレスが align の倍数かどうか
bool IsAddressAligned(const void* p, std::size_t align)
{
    return reinterpret_cast<std::uintptr_t>(p) % align == 0;
}

// p を含むページの状態（MEM_RESERVE / MEM_COMMIT / MEM_FREE）を返す
DWORD QueryState(const void* p)
{
    MEMORY_BASIC_INFORMATION info{};
    ::VirtualQuery(p, &info, sizeof(info));
    return info.State;
}

} // namespace

//------------------------------------------------------------------------------
// 3.1 / 3.2 仮想メモリ
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, PageSizeAndAllocationGranularity)
{
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);

    // x64 Windows のページサイズは 4KB、予約の単位（アロケーション粒度）は 64KB
    EXPECT_EQ(info.dwPageSize, 4u * 1024u);
    EXPECT_EQ(info.dwAllocationGranularity, 64u * 1024u);
}

TEST(MemoryBasicsTest, ReserveThenCommit)
{
    constexpr std::size_t kPage = 4 * 1024;
    constexpr std::size_t kReserveSize = 1024 * 1024;

    // 予約：アドレス空間だけを確保する。物理メモリはまだ使わない
    auto* base = static_cast<std::byte*>(::VirtualAlloc(nullptr, kReserveSize, MEM_RESERVE, PAGE_NOACCESS));
    ASSERT_NE(base, nullptr);
    EXPECT_TRUE(IsAddressAligned(base, 64 * 1024)); // 予約の先頭は 64KB 境界になる
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_RESERVE));

    // コミット：予約した範囲の一部に物理メモリ（またはページファイル）を割り当てる
    void* committed = ::VirtualAlloc(base + kPage, kPage, MEM_COMMIT, PAGE_READWRITE);
    ASSERT_EQ(committed, base + kPage);
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_RESERVE));             // 先頭ページは予約のまま
    EXPECT_EQ(QueryState(base + kPage), static_cast<DWORD>(MEM_COMMIT));      // コミットしたページ
    EXPECT_EQ(QueryState(base + 2 * kPage), static_cast<DWORD>(MEM_RESERVE)); // 次のページも予約のまま

    // コミットしたばかりのメモリは 0 で埋められている
    for (std::size_t i = 0; i < kPage; ++i)
    {
        ASSERT_EQ(base[kPage + i], std::byte{0});
    }

    // デコミット：物理メモリを返す。アドレス空間は予約されたまま残る
    ASSERT_TRUE(::VirtualFree(base + kPage, kPage, MEM_DECOMMIT));
    EXPECT_EQ(QueryState(base + kPage), static_cast<DWORD>(MEM_RESERVE));

    // 解放：予約ごと返す。サイズには 0 を渡す決まり
    ASSERT_TRUE(::VirtualFree(base, 0, MEM_RELEASE));
    EXPECT_EQ(QueryState(base), static_cast<DWORD>(MEM_FREE));
}

//------------------------------------------------------------------------------
// 3.3 アライメント
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, AlignmentOfTypes)
{
    EXPECT_EQ(alignof(char), 1u);
    EXPECT_EQ(alignof(int), 4u);
    EXPECT_EQ(alignof(double), 8u);
    EXPECT_EQ(alignof(void*), 8u);

    // MSVC では max_align_t は 8 だが、new が保証するアライメントは 16
    EXPECT_EQ(alignof(std::max_align_t), 8u);
    EXPECT_EQ(__STDCPP_DEFAULT_NEW_ALIGNMENT__, 16u);

    struct alignas(64) CacheAligned
    {
        int value;
    };
    EXPECT_EQ(alignof(CacheAligned), 64u);
    EXPECT_EQ(sizeof(CacheAligned), 64u); // サイズはアライメントの倍数に切り上げられる
}

TEST(MemoryBasicsTest, PaddingDependsOnMemberOrder)
{
    struct Bad
    {
        char a; // 1 バイト + 詰め物 3 バイト
        int b;  // 4 バイト
        char c; // 1 バイト + 詰め物 3 バイト
    };
    struct Good
    {
        int b;  // 4 バイト
        char a; // 1 バイト
        char c; // 1 バイト + 詰め物 2 バイト
    };
    EXPECT_EQ(sizeof(Bad), 12u);
    EXPECT_EQ(sizeof(Good), 8u);
}

TEST(MemoryBasicsTest, PowerOfTwoAlignmentByMask)
{
    // 2 のべき乗のアライメントなら、切り上げはビット演算でできる
    constexpr std::size_t kAlign = 16;
    constexpr std::size_t kMask = kAlign - 1;
    EXPECT_EQ((std::size_t{1} + kMask) & ~kMask, 16u);
    EXPECT_EQ((std::size_t{16} + kMask) & ~kMask, 16u);
    EXPECT_EQ((std::size_t{17} + kMask) & ~kMask, 32u);
}

//------------------------------------------------------------------------------
// 3.4 キャッシュ
//------------------------------------------------------------------------------

TEST(MemoryBasicsTest, CacheLineSize)
{
    // x64 のキャッシュラインは 64 バイト
    EXPECT_EQ(std::hardware_destructive_interference_size, 64u);
    EXPECT_EQ(std::hardware_constructive_interference_size, 64u);
}

//------------------------------------------------------------------------------
// 3.6 オブジェクトの生存期間
//------------------------------------------------------------------------------

namespace {

struct Counter
{
    static inline int s_alive = 0;
    int value;

    explicit Counter(int v) : value(v) { ++s_alive; }
    ~Counter() { --s_alive; }
};

struct Vec3
{
    float x, y, z;
};

} // namespace

TEST(MemoryBasicsTest, ConstructAtAndDestroyAt)
{
    // アロケータが返すのは「ただのバイト列」。オブジェクトは自分で作り、自分で壊す
    alignas(Counter) std::byte storage[sizeof(Counter)];

    Counter* c = std::construct_at(reinterpret_cast<Counter*>(storage), 42);
    EXPECT_EQ(c->value, 42);
    EXPECT_EQ(Counter::s_alive, 1);

    std::destroy_at(c);
    EXPECT_EQ(Counter::s_alive, 0);
}

TEST(MemoryBasicsTest, PlacementNewAndLaunder)
{
    alignas(Counter) std::byte storage[sizeof(Counter)];
    auto* first = ::new (storage) Counter(1);
    std::destroy_at(first);

    ::new (storage) Counter(2);
    // 元のバイト列のアドレスから新しいオブジェクトに触るときは std::launder を通す
    Counter* second = std::launder(reinterpret_cast<Counter*>(storage));
    EXPECT_EQ(second->value, 2);
    std::destroy_at(second);
}

TEST(MemoryBasicsTest, StartLifetimeAsForTrivialTypes)
{
    // ファイルから読んだバイト列などを、コピーせずにそのまま構造体として扱う
    alignas(Vec3) std::byte bytes[sizeof(Vec3)]{};
    const float values[3] = {1.0f, 2.0f, 3.0f};
    std::memcpy(bytes, values, sizeof(values));

    Vec3* v = std::start_lifetime_as<Vec3>(bytes);
    EXPECT_FLOAT_EQ(v->x, 1.0f);
    EXPECT_FLOAT_EQ(v->y, 2.0f);
    EXPECT_FLOAT_EQ(v->z, 3.0f);
}
```


テストの内容を簡単に説明します。

- `PageSizeAndAllocationGranularity`：ページサイズが 4KB、予約の単位が 64KB であることを確かめます。
- `ReserveThenCommit`：予約したページが `MEM_RESERVE`、コミットしたページだけが `MEM_COMMIT` になること、コミットしたメモリが 0 で埋められていること、デコミットすると予約に戻ることを `VirtualQuery` で確かめます。
- `AlignmentOfTypes`：MSVC の `max_align_t` が 8 で、`new` のアライメントが 16 であることを確かめます。
- `PaddingDependsOnMemberOrder`：メンバの順番で構造体の大きさが変わることを確かめます。
- `ConstructAtAndDestroyAt` / `PlacementNewAndLaunder` / `StartLifetimeAsForTrivialTypes`：3.6節のコードが期待どおりに動くことを確かめます。

### 学習ベンチマーク

**`Benchmarks/Learning/MemoryBasicsBenchmarks.cpp`**（新規）

```cpp
// 第3章の学習ベンチマーク。
// キャッシュとページフォールトが速さにどれだけ影響するかを確かめる。

#include <benchmark/benchmark.h>

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

namespace {

// 1 キャッシュライン（64 バイト）に 1 つずつ置く「次の要素の番号」
struct alignas(64) Node
{
    std::uint32_t next;
};

// 0 → 1 → 2 → … の順につながったリスト（順番どおりのアクセス）
std::vector<Node> MakeSequentialChain(std::size_t count)
{
    std::vector<Node> nodes(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        nodes[i].next = static_cast<std::uint32_t>((i + 1) % count);
    }
    return nodes;
}

// ランダムな順につながったリスト（飛び飛びのアクセス）
std::vector<Node> MakeRandomChain(std::size_t count)
{
    std::vector<std::uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0u);
    std::shuffle(order.begin() + 1, order.end(), std::mt19937{12345});

    std::vector<Node> nodes(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        nodes[order[i]].next = order[(i + 1) % count];
    }
    return nodes;
}

void RunChase(benchmark::State& state, const std::vector<Node>& nodes)
{
    std::uint32_t index = 0;
    for (auto _ : state)
    {
        // 次の番号は、今の要素を読むまで分からない
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            index = nodes[index].next;
        }
        benchmark::DoNotOptimize(index);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(nodes.size()));
    state.counters["KiB"] = static_cast<double>(nodes.size() * sizeof(Node)) / 1024.0;
}

} // namespace

// 3.4 キャッシュ：データの大きさとアクセス順による違い
static void BM_PointerChase_Sequential(benchmark::State& state)
{
    const auto nodes = MakeSequentialChain(static_cast<std::size_t>(state.range(0)));
    RunChase(state, nodes);
}
BENCHMARK(BM_PointerChase_Sequential)->RangeMultiplier(8)->Range(256, 1 << 20);

static void BM_PointerChase_Random(benchmark::State& state)
{
    const auto nodes = MakeRandomChain(static_cast<std::size_t>(state.range(0)));
    RunChase(state, nodes);
}
BENCHMARK(BM_PointerChase_Random)->RangeMultiplier(8)->Range(256, 1 << 20);

// 3.1 仮想メモリ：コミットしたばかりのページに初めて触れるコスト（ページフォールト）
static void BM_TouchPages_FirstTouch(benchmark::State& state)
{
    constexpr std::size_t kPage = 4096;
    const auto pageCount = static_cast<std::size_t>(state.range(0));
    const std::size_t size = pageCount * kPage;

    for (auto _ : state)
    {
        state.PauseTiming();
        auto* p = static_cast<std::byte*>(::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        state.ResumeTiming();

        for (std::size_t i = 0; i < size; i += kPage)
        {
            p[i] = std::byte{1};
        }
        benchmark::ClobberMemory();

        state.PauseTiming();
        ::VirtualFree(p, 0, MEM_RELEASE);
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(pageCount));
}
BENCHMARK(BM_TouchPages_FirstTouch)->Arg(256);

// 比較用：すでに触れたことのあるページに書き込むコスト
static void BM_TouchPages_AlreadyTouched(benchmark::State& state)
{
    constexpr std::size_t kPage = 4096;
    const auto pageCount = static_cast<std::size_t>(state.range(0));
    const std::size_t size = pageCount * kPage;

    auto* p = static_cast<std::byte*>(::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    std::fill_n(p, size, std::byte{0});

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < size; i += kPage)
        {
            p[i] = std::byte{1};
        }
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(pageCount));
    ::VirtualFree(p, 0, MEM_RELEASE);
}
BENCHMARK(BM_TouchPages_AlreadyTouched)->Arg(256);
```


`BM_PointerChase_*` は、配列の要素を「次の要素の番号」に従ってたどります。各要素は 64 バイト（1キャッシュライン）にしてあるので、1要素を読むたびに新しいキャッシュラインに触ります。次の番号は今の要素を読むまで分からないので、CPU は先回りして読むことができません。

- `Sequential`：0 → 1 → 2 → … と順番にたどる。ハードウェアプリフェッチが効く
- `Random`：ランダムな順にたどる。プリフェッチが効かない

`BM_TouchPages_*` は、コミットしたばかりのページに初めて書き込むコストと、すでに触れたページに書き込むコストを比べます。`state.PauseTiming()` と `state.ResumeTiming()` で、`VirtualAlloc` と `VirtualFree` の時間は計測から外しています。

### プロジェクトファイルへの追加

新しいファイルをプロジェクトに追加します。

**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -36,12 +36,13 @@
   <ItemDefinitionGroup>
     <Link>
       <SubSystem>Console</SubSystem>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
+    <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="VersionTests.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -38,12 +38,13 @@
       <SubSystem>Console</SubSystem>
       <!-- Google Benchmark が使う Windows のライブラリ -->
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
+    <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
   </ItemGroup>
   <ItemGroup>
     <ProjectReference Include="..\Allocators\Allocators.vcxproj">
       <Project>{171BF1BB-4323-4C80-9C69-59FC5D77881D}</Project>
```


`alignas(64)` を付けた構造体は大きさが 64 バイトに切り上げられ、MSVC は「アライメント指定子のために構造体がパッドされました」という警告 C4324 を出します。アロケータでは意図して `alignas` を使う場面が多いので、この警告は共通設定で無効にします。

**`Build/Common.props`**（変更）

```diff
@@ -22,12 +22,14 @@
       <ConformanceMode>true</ConformanceMode>
       <WarningLevel>Level4</WarningLevel>
       <TreatWarningAsError>true</TreatWarningAsError>
       <!-- <...> で読み込むヘッダ（GoogleTest など）は外部ヘッダとして警告を出さない -->
       <TreatAngleIncludeAsExternal>true</TreatAngleIncludeAsExternal>
       <ExternalWarningLevel>TurnOffAllWarnings</ExternalWarningLevel>
+      <!-- C4324: alignas による詰め物の警告。アロケータでは意図して使うので無効にする -->
+      <DisableSpecificWarnings>4324;%(DisableSpecificWarnings)</DisableSpecificWarnings>
       <MultiProcessorCompilation>true</MultiProcessorCompilation>
       <AdditionalOptions>/utf-8 /Zc:__cplusplus /Zc:preprocessor %(AdditionalOptions)</AdditionalOptions>
       <AdditionalIncludeDirectories>$(GmemRoot)Allocators\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
       <PreprocessorDefinitions>NOMINMAX;WIN32_LEAN_AND_MEAN;%(PreprocessorDefinitions)</PreprocessorDefinitions>
       <BasicRuntimeChecks Condition="'$(EnableASAN)' == 'true'">Default</BasicRuntimeChecks>
     </ClCompile>
```


### 実行結果

Release 構成でビルドして、学習ベンチマークだけを実行します。`--benchmark_filter` には、実行するベンチマークの名前を正規表現で指定します。

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="PointerChase|TouchPages"
```

筆者の環境での結果です（L1 48KB、L2 1.25MB、L3 30MB）。

```text
BM_PointerChase_Sequential/256            313 ns          300 ns      2240000 KiB=16 items_per_second=853.492M/s
BM_PointerChase_Sequential/512            624 ns          614 ns      1120000 KiB=32 items_per_second=834.095M/s
BM_PointerChase_Sequential/4096          6473 ns         6417 ns       112000 KiB=256 items_per_second=638.264M/s
BM_PointerChase_Sequential/32768        51934 ns        51925 ns        13842 KiB=2.048k items_per_second=631.06M/s
BM_PointerChase_Sequential/262144      565138 ns       551471 ns         1445 KiB=16.384k items_per_second=475.354M/s
BM_PointerChase_Sequential/1048576    4575267 ns      4603795 ns          112 KiB=65.536k items_per_second=227.763M/s
BM_PointerChase_Random/256                310 ns          300 ns      2240000 KiB=16 items_per_second=853.492M/s
BM_PointerChase_Random/512                624 ns          609 ns      1000000 KiB=32 items_per_second=840.205M/s
BM_PointerChase_Random/4096             13342 ns        13184 ns        49778 KiB=256 items_per_second=310.691M/s
BM_PointerChase_Random/32768           419460 ns       418452 ns         1867 KiB=2.048k items_per_second=78.3077M/s
BM_PointerChase_Random/262144        15007209 ns     15000000 ns           75 KiB=16.384k items_per_second=17.4763M/s
BM_PointerChase_Random/1048576      104218711 ns    102430556 ns            9 KiB=65.536k items_per_second=10.2369M/s
BM_TouchPages_FirstTouch/256           107701 ns        97656 ns         5600 items_per_second=2.62144M/s
BM_TouchPages_AlreadyTouched/256          621 ns          614 ns      1120000 items_per_second=417.047M/s
```

1要素あたりの時間に直すと、次のようになります。

| データの大きさ | 収まる場所 | Sequential | Random |
|---|---|---|---|
| 16KB / 32KB | L1 | 約 1.2ns | 約 1.2ns |
| 256KB | L2 | 約 1.6ns | 約 3.2ns |
| 2MB | L3 | 約 1.6ns | 約 13ns |
| 16MB | L3（TLB ミスが増える） | 約 2.2ns | 約 57ns |
| 64MB | メインメモリ | 約 4.4ns | 約 98ns |

データが L1 に収まるうちは、順番によらず同じ速さです。データが大きくなると、ランダムなアクセスは順番どおりのアクセスの **20倍以上**遅くなります。これがキャッシュミスとプリフェッチの効果です。オブジェクトをメモリ上に連続して並べるアロケータが、確保した後の処理まで速くする理由がここにあります。

ページへの書き込みは、すでに触れたページなら1ページあたり約 2.4ns ですが、初めて触れるページでは約 **380ns** かかりました。ファーストタッチは通常の書き込みの 150 倍以上のコストです。ゲームの実行中に新しいページに触れると、この遅延がフレームの途中で突然発生します。対策として、[第5章](chapter05.md)では、必要なページを前もってコミットし、触れておく方法を扱います。

## まとめ

- 仮想メモリでは、アドレス空間の**予約**と物理メモリの**コミット**を分けられる。本書は「予約は大きく、コミットは必要な分だけ」という方針を取る
- 予約は 64KB 単位、コミットは 4KB 単位。予約だけのページはアクセスするとクラッシュするので、ガードページとして使える
- アロケータは要求されたアライメントを必ず守る。アライメントは 2 のべき乗なので、ビット演算で計算できる
- 速さの多くはキャッシュミスで決まる。連続したメモリに並べると、確保した後の処理も速くなる
- 断片化には内部断片化と外部断片化がある。アロケータごとに違う方法で対処する
- 確保したメモリにオブジェクトを作るには `std::construct_at`、ファイルのバイト列をそのまま使うには C++23 の `std::start_lifetime_as` を使う

次章では、本書のすべてのアロケータが従う共通のインターフェースを設計します。
