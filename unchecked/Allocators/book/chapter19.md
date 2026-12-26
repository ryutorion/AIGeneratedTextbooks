# 第19章 アトミックリニアアロケータ

[← 前章：ロックによるスレッドセーフ化](chapter18.md) ｜ [目次へ戻る](README.md) ｜ [次章：ロックフリープールアロケータ →](chapter20.md)

[第18章](chapter18.md)では、ロックのコストそのもの（1回あたり約 7ns）と、ロックの奪い合いによって、スレッドを増やすほど遅くなることを見ました。本章からは、**ロックを使わない**アロケータを作ります。

最初は、最も単純な[第7章](chapter07.md)のリニアアロケータです。リニアアロケータの確保は「オフセットを進める」だけなので、この操作をアトミックにすれば、ロックなしで複数のスレッドから確保できます。ジョブシステムのワーカーが、フレームの一時データを並列に書き込む場面で使います。

## 19.1 `fetch_add` によるロックフリーなバンプ確保

### fetch_add 1回で確保する

リニアアロケータの確保は、次の2つの手順でした。

1. 現在のオフセットを読み、アライメントに合わせた位置と、新しいオフセットを計算する
2. オフセットを新しい値に書き換える

複数のスレッドが同時にこれを行うと、2つのスレッドが同じオフセットを読んで、同じ範囲を返してしまいます。1 と 2 をアトミックに行う必要があります。

素直な方法は、[第17章](chapter17.md)の CAS のループです。

```cpp
std::size_t offset = m_offset.load();
std::size_t newOffset;
do
{
    newOffset = AlignUp(offset, alignment) + size;
} while (!m_offset.compare_exchange_weak(offset, newOffset));
```

これでも正しく動きますが、他のスレッドと同時に書き換えようとすると CAS が失敗し、やり直しになります。スレッドが多いと、やり直しが何度も続く可能性があります。

もっと良い方法があります。**`fetch_add`** を使うのです。`fetch_add(n)` は「今の値を返し、値に n を足す」をアトミックに行う操作で、CAS と違って**必ず成功します**。他のスレッドと同時に呼んでも、ハードウェアが順番に処理し、それぞれのスレッドに違う値が返ります。

```cpp
const std::size_t offset = m_offset.fetch_add(reserve); // [offset, offset + reserve) が自分のもの
```

やり直しがないので、どのスレッドも決まった手順で確保を終えられます。このように、他のスレッドの状況に関係なく、すべてのスレッドが有限の手順で処理を終えられる性質を **wait-free** と呼びます。ロックフリー（誰か1人は必ず進む）より強い保証です。

### アライメントの工夫

`fetch_add` の問題は、「足す量」を、オフセットを読む**前に**決める必要があることです。アライメントの詰め物の量は、オフセットが分からないと計算できません。

本書の実装では、次の工夫でこれを解決しています。

- 大きさを **16 の倍数に切り上げて**から足す。こうすると、オフセットは常に 16 の倍数になり、16 以下のアライメントは何もしなくてもそろう
- 16 より大きいアライメント（たとえば 64）が要求されたときは、`size + (alignment - 16)` バイトを確保し、その範囲の中でそろえる。最大で `alignment - 16` バイトが無駄になる

ゲームの確保の大半は 16 以下のアライメントなので、ほとんどの確保で無駄は出ません。

### 容量を超えたとき

`fetch_add` で足した後に容量を超えていたら、確保は失敗です。このとき、オフセットは容量を超えた値のまま進んでしまいます。元に戻そうとすると、その間に他のスレッドが確保しているかもしれず、正しく戻せません。

そこで、**戻さずにそのままにします**。オフセットが容量を超えた後は、どの確保も必ず失敗します。容量を使い切ったアロケータは、次の `Reset` まで使えない、という単純な規則です。使用量（`Used`）は、容量で止まって見えるようにしています。

## 19.2 実装

**`Allocators/include/gmem/AtomicLinearAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// AtomicLinearAllocator
//   複数のスレッドから同時に確保できるリニアアロケータ。ロックを使わず、fetch_add 1回で確保する。
//   - 確保：オフセットを fetch_add で進めるだけ。どのスレッドも待たされない（wait-free）
//   - 解放：個別の解放はできない。Reset で全部を解放する
//   - Reset は、どのスレッドも確保していないとき（フレームの区切りなど）に1つのスレッドから呼ぶ
//------------------------------------------------------------------------------

class AtomicLinearAllocator
{
public:
    // 確保の単位。大きさをこの倍数に切り上げると、オフセットが常にこの倍数になる
    static constexpr std::size_t kGranularity = kDefaultAlignment;

    AtomicLinearAllocator() noexcept = default;
    AtomicLinearAllocator(void* buffer, std::size_t size) noexcept;

    // 全体がコミット済みの領域（Upfront）を渡すこと
    explicit AtomicLinearAllocator(ArenaRegion& region) noexcept;

    AtomicLinearAllocator(const AtomicLinearAllocator&) = delete;
    AtomicLinearAllocator& operator=(const AtomicLinearAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        GMEM_ASSERT(IsPowerOfTwo(alignment), "alignment は 2 のべき乗であること");
        if (size > m_capacity)
        {
            return nullptr;
        }

        // オフセットは常に 16 の倍数なので、16 以下のアライメントは何もしなくてもそろう。
        // それより大きいアライメントは、余分に確保した範囲の中でそろえる（最大で alignment - 16 バイトの無駄）
        const std::size_t extra = alignment > kGranularity ? alignment - kGranularity : 0;
        const std::size_t reserve = AlignUp(size, kGranularity) + extra;

        // fetch_add は必ず成功する。他のスレッドと同時に呼んでも、それぞれ違う範囲が返る
        const std::size_t offset = m_offset.fetch_add(reserve, std::memory_order_relaxed);
        if (offset > m_capacity || reserve > m_capacity - offset) [[unlikely]]
        {
            return nullptr; // 容量を超えた。オフセットは進んだままだが、以後の確保もすべて失敗するだけ
        }

        std::byte* ptr = AlignUp(m_begin + offset, alignment);
        DebugFill(ptr, size, kAllocatedFill);
        return ptr;
    }

    // 個別の解放はできないので何もしない
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保したメモリではありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_begin, Used());
    }

    // すべてを解放する。他のスレッドが確保していないときに呼ぶこと
    void Reset() noexcept;

    // 使用中のバイト数（容量を超えて失敗した分は含まない）
    [[nodiscard]] std::size_t Used() const noexcept
    {
        return std::min(m_offset.load(std::memory_order_relaxed), m_capacity);
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    // これまでの Reset の直前の使用量の最大値
    [[nodiscard]] std::size_t PeakUsed() const noexcept
    {
        return std::max(m_peak, Used());
    }

    //--------------------------------------------------------------------------
    // UserScope：このアロケータを使っている間、利用者の数を数える RAII クラス。
    // ジョブの始めに作り、終わりに壊す。利用者がいるのに Reset するとアサートに失敗する
    //--------------------------------------------------------------------------
    class UserScope
    {
    public:
        explicit UserScope(AtomicLinearAllocator& allocator) noexcept : m_allocator(allocator)
        {
            m_allocator.m_activeUsers.fetch_add(1, std::memory_order_acquire);
        }

        ~UserScope()
        {
            m_allocator.m_activeUsers.fetch_sub(1, std::memory_order_release);
        }

        UserScope(const UserScope&) = delete;
        UserScope& operator=(const UserScope&) = delete;

    private:
        AtomicLinearAllocator& m_allocator;
    };

    //--------------------------------------------------------------------------
    // LocalBuffer：1つのスレッドだけが使う、チャンク単位の切り出し口。
    //   親のアロケータから chunkSize バイトのチャンクを fetch_add 1回で受け取り、その中では
    //   アトミック操作なしでリニアアロケータと同じように切り出す。
    //   アトミック操作の回数がチャンクごとに1回になるので、多数のスレッドでも競合しにくい。
    //   チャンクの使い残しは無駄になる。親を Reset する前に、LocalBuffer を壊すか Reset すること
    //--------------------------------------------------------------------------
    class LocalBuffer
    {
    public:
        explicit LocalBuffer(AtomicLinearAllocator& parent, std::size_t chunkSize = 64 * 1024) noexcept
            : m_parent(&parent), m_chunkSize(chunkSize)
        {
        }

        [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
        {
            std::byte* ptr = AlignUp(m_cursor, alignment);
            if (m_cursor == nullptr || ptr > m_end || size > static_cast<std::size_t>(m_end - ptr)) [[unlikely]]
            {
                return Refill(size, alignment);
            }
            m_cursor = ptr + size;
            return ptr;
        }

        void Deallocate(void*) noexcept {}

        // 手元のチャンクを捨てる（親の Reset の前に呼ぶ）
        void Reset() noexcept
        {
            m_cursor = nullptr;
            m_end = nullptr;
        }

    private:
        GMEM_NOINLINE void* Refill(std::size_t size, std::size_t alignment) noexcept
        {
            // 大きな確保は、チャンクを経由せずに親から直接受け取る
            if (size + alignment > m_chunkSize / 4)
            {
                return m_parent->Allocate(size, alignment);
            }
            auto* chunk = static_cast<std::byte*>(m_parent->Allocate(m_chunkSize, kGranularity));
            if (chunk == nullptr)
            {
                return nullptr;
            }
            m_cursor = chunk;
            m_end = chunk + m_chunkSize;
            return Allocate(size, alignment);
        }

        AtomicLinearAllocator* m_parent;
        std::size_t m_chunkSize;
        std::byte* m_cursor = nullptr;
        std::byte* m_end = nullptr;
    };

private:
    std::byte* m_begin = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_peak = 0;
    // 確保のたびに全スレッドが書き込む変数なので、他のメンバと別のキャッシュラインに置く
    alignas(kCacheLineSize) std::atomic<std::size_t> m_offset{0};
    alignas(kCacheLineSize) std::atomic<std::uint32_t> m_activeUsers{0};
};

} // namespace gmem
```


**`Allocators/src/AtomicLinearAllocator.cpp`**（新規）

```cpp
#include "gmem/AtomicLinearAllocator.h"

#include "gmem/MemoryArena.h"

namespace gmem {

AtomicLinearAllocator::AtomicLinearAllocator(void* buffer, std::size_t size) noexcept
{
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    // 先頭を 16 バイト境界にそろえ、容量も 16 の倍数にする
    auto* begin = static_cast<std::byte*>(buffer);
    m_begin = AlignUp(begin, kGranularity);
    const auto padding = static_cast<std::size_t>(m_begin - begin);
    m_capacity = size > padding ? AlignDown(size - padding, kGranularity) : 0;
}

AtomicLinearAllocator::AtomicLinearAllocator(ArenaRegion& region) noexcept
    : AtomicLinearAllocator(region.Base(), region.CommittedSize() == region.Size() ? region.Size() : 0)
{
    // 複数のスレッドから同時にコミットを増やすのは難しいので、全体がコミット済みの領域だけを受け付ける
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "AtomicLinearAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

void AtomicLinearAllocator::Reset() noexcept
{
    GMEM_ASSERT(m_activeUsers.load(std::memory_order_acquire) == 0,
                "このアロケータを使っているスレッドがあるのに Reset しようとしています");
    const std::size_t used = Used();
    m_peak = std::max(m_peak, used);
    DebugFill(m_begin, used, kFreedFill);
    m_offset.store(0, std::memory_order_relaxed);
}

} // namespace gmem
```


### オフセットを別のキャッシュラインに置く

`m_offset` は、確保のたびに全スレッドが書き込む変数です。`alignas(kCacheLineSize)` で、他のメンバ（`m_begin`、`m_capacity` などの読むだけの値）とは別のキャッシュラインに置いています。同じキャッシュラインにあると、`m_capacity` を読むだけのスレッドも、[第17章](chapter17.md)のフォールスシェアリングに巻き込まれるからです。

### メモリオーダー

`fetch_add` は `memory_order_relaxed` で十分です。確保は「どの範囲が自分のものか」を決めるだけで、他のスレッドが書いたデータを読むわけではないからです。確保したメモリに書いたデータを他のスレッドに渡すときの同期は、ジョブシステムの側（ジョブの完了の通知など）が責任を持ちます。

## 19.3 フレーム境界での安全なリセット

`Reset` は、オフセットを 0 に戻すだけです。ただし、**他のスレッドが確保している最中に呼んではいけません**。確保の途中のスレッドが、リセット後の範囲に書き込んでしまうからです。

ゲームでは、`Reset` はフレームの区切りで、ジョブシステムが全ワーカーの仕事の完了を確かめた後に、メインスレッドから呼びます。この規則を守らせるために、`UserScope` という RAII クラスを用意しました。

```cpp
void Job(gmem::AtomicLinearAllocator& frameMemory)
{
    gmem::AtomicLinearAllocator::UserScope scope(frameMemory); // 使っている間、利用者の数が 1 増える
    auto* data = frameMemory.Allocate(...);
    // ...
}

// メインスレッド：フレームの区切り
frameMemory.Reset(); // 利用者が残っていればアサートに失敗する
```

利用者の数を数えるアトミック変数も、`m_offset` とは別のキャッシュラインに置いています。`UserScope` を作るのはジョブ1つにつき1回なので、確保のたびに数えるよりずっと安上がりです。

## 19.4 チャンク単位の確保（`LocalBuffer`）

### wait-free でも速いとは限らない

`fetch_add` で作ったアロケータは、ロックを使わず、待ちもありません。それなら、スレッドを増やすほど速くなるはずです――と考えたくなりますが、19.6節のベンチマークでは、**2 スレッド以上で急激に遅く**なりました。

原因は、`m_offset` そのものです。全スレッドが同じ変数に `fetch_add` するので、そのキャッシュラインがコアの間を行き来し続けます（[第17章](chapter17.md)の `BM_AtomicFetchAdd_Shared`）。ロックはなくても、**1つの共有された変数への書き込み**が、ロックと同じように処理を直列にしてしまうのです。

### アトミック操作の回数を減らす

解決策は、アトミック操作の回数を減らすことです。各スレッドが、親のアロケータから**チャンク**（たとえば 64KB）を `fetch_add` 1回でまとめて受け取り、その中では普通のリニアアロケータと同じように、アトミック操作なしで切り出します。チャンクを使い切ったら、次のチャンクを受け取ります。

```text
親のアロケータ: [スレッドAのチャンク][スレッドBのチャンク][スレッドAの次のチャンク] ...
                  ↓ A は自分のチャンクの中で、アトミック操作なしで切り出す
```

64 バイトのブロックなら、1つのチャンクで 1000 回の確保ができるので、`fetch_add` の回数は 1000 分の 1 になります。これを実装したのが `LocalBuffer` です（`AtomicLinearAllocator.h` の後半）。

- `LocalBuffer` は1つのスレッドだけが使う。スレッドごと（ジョブごと）に作る
- チャンクの 1/4 を超える大きな確保は、チャンクを経由せず、親から直接受け取る（チャンクの大部分を無駄にしないため）
- チャンクの使い残しは、フレームの終わりまで無駄になる。スレッドの数 × チャンクの大きさが、最大の無駄の目安になる

このように、**共有の資源から、まとめて手元に取ってきて、手元ではロックもアトミック操作もなしで使う**という考え方は、マルチスレッドのアロケータの最も重要な設計の原則です。次章以降のスレッドローカルキャッシュも、同じ考え方に基づいています。

## 19.5 テスト

**`Tests/AtomicLinearAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <barrier>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>

using namespace gmem::literals;
using gmem::AtomicLinearAllocator;

static_assert(gmem::Allocator<AtomicLinearAllocator>);
static_assert(gmem::OwningAllocator<AtomicLinearAllocator>);
static_assert(gmem::ResettableAllocator<AtomicLinearAllocator>);

//------------------------------------------------------------------------------
// 共通テスト（1つのスレッド）
//------------------------------------------------------------------------------

namespace {

struct AtomicLinearEnv
{
    static constexpr bool kCanDeallocate = false;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB;

    AtomicLinearEnv() : region(MakeRegion(arena)), allocator(*region) {}

    static gmem::ArenaRegion* MakeRegion(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        return *arena.CreateRegion({.name = "AtomicLinear", .size = kCapacity});
    }

    AtomicLinearAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region;
    AtomicLinearAllocator allocator;
};

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(AtomicLinear, AllocatorConformanceTest, ::testing::Types<AtomicLinearEnv>);
} // namespace gmem::test

//------------------------------------------------------------------------------
// 固有のテスト
//------------------------------------------------------------------------------

TEST(AtomicLinearAllocatorTest, SizesAreRoundedToGranularity)
{
    alignas(64) std::byte buffer[1024];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    auto* a = static_cast<std::byte*>(allocator.Allocate(1));
    auto* b = static_cast<std::byte*>(allocator.Allocate(17));
    auto* c = static_cast<std::byte*>(allocator.Allocate(8));
    EXPECT_EQ(b - a, 16); // 1 バイトでも 16 バイト進む
    EXPECT_EQ(c - b, 32); // 17 バイトは 32 バイトに切り上げ
    EXPECT_EQ(allocator.Used(), 64u);
}

TEST(AtomicLinearAllocatorTest, LargeAlignmentWastesAtMostAlignmentMinusGranularity)
{
    alignas(64) std::byte buffer[1024];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    ASSERT_NE(allocator.Allocate(16), nullptr);
    void* aligned = allocator.Allocate(16, 64);
    EXPECT_TRUE(gmem::IsAligned(aligned, 64));
    EXPECT_EQ(allocator.Used(), 16u + 16u + 48u); // 16 + (16 + 64 - 16)
}

TEST(AtomicLinearAllocatorTest, ExhaustionKeepsFailing)
{
    alignas(64) std::byte buffer[256];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    EXPECT_NE(allocator.Allocate(200), nullptr);
    EXPECT_EQ(allocator.Allocate(100), nullptr);
    EXPECT_EQ(allocator.Allocate(16), nullptr); // オフセットは容量を超えたままなので、小さくても失敗する
    EXPECT_EQ(allocator.Used(), 256u);          // 使用量は容量で止まって見える

    allocator.Reset();
    EXPECT_NE(allocator.Allocate(16), nullptr);
    EXPECT_EQ(allocator.PeakUsed(), 256u);
}

TEST(AtomicLinearAllocatorTest, ConcurrentAllocationsNeverOverlap)
{
    constexpr int kThreads = 8;
    constexpr int kPerThread = 20'000;
    std::vector<std::byte> buffer(32_MiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());

    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<std::vector<Block>> blocks(kThreads);
    std::barrier start(kThreads);

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&, t] {
            AtomicLinearAllocator::UserScope scope(allocator);
            std::mt19937 rng(static_cast<std::uint32_t>(t));
            start.arrive_and_wait(); // 全スレッドが一斉に確保を始める
            for (int i = 0; i < kPerThread; ++i)
            {
                const std::size_t size = 1 + rng() % 128;
                const std::size_t alignment = std::size_t{1} << (rng() % 7); // 1 〜 64
                void* p = allocator.Allocate(size, alignment);
                ASSERT_NE(p, nullptr);
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                const auto seed = static_cast<std::uint32_t>(t * kPerThread + i);
                gmem::test::FillPattern(p, size, seed);
                blocks[t].push_back({p, size, seed});
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }

    // すべてのスレッドが書き終わった後、どのブロックの模様も壊れていない＝重なっていない
    for (const auto& perThread : blocks)
    {
        for (const Block& block : perThread)
        {
            ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        }
    }
}

TEST(AtomicLinearAllocatorTest, ConcurrentExhaustionIsSafe)
{
    // 容量が足りなくなるまで、全スレッドで同時に確保する
    constexpr int kThreads = 8;
    std::vector<std::byte> buffer(64_KiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());
    std::atomic<std::size_t> succeeded{0};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&] {
            while (allocator.Allocate(64) != nullptr)
            {
                succeeded.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(succeeded.load(), 64_KiB / 64); // ちょうど容量分だけ成功し、超えた分はすべて失敗する
}

TEST(AtomicLinearAllocatorTest, LocalBuffersFromManyThreadsNeverOverlap)
{
    constexpr int kThreads = 8;
    constexpr int kPerThread = 20'000;
    std::vector<std::byte> buffer(64_MiB);
    AtomicLinearAllocator allocator(buffer.data(), buffer.size());

    struct Block
    {
        void* ptr;
        std::size_t size;
        std::uint32_t seed;
    };
    std::vector<std::vector<Block>> blocks(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&, t] {
            AtomicLinearAllocator::LocalBuffer local(allocator, 16 * 1024); // スレッドごとの切り出し口
            std::mt19937 rng(static_cast<std::uint32_t>(t));
            for (int i = 0; i < kPerThread; ++i)
            {
                // ときどきチャンクの 1/4 を超える大きな確保（親から直接受け取る）を混ぜる
                const std::size_t size = i % 100 == 0 ? 8000 : 1 + rng() % 128;
                const std::size_t alignment = std::size_t{1} << (rng() % 7);
                void* p = local.Allocate(size, alignment);
                ASSERT_NE(p, nullptr);
                ASSERT_TRUE(gmem::IsAligned(p, alignment));
                const auto seed = static_cast<std::uint32_t>(t * kPerThread + i);
                gmem::test::FillPattern(p, size, seed);
                blocks[t].push_back({p, size, seed});
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }
    for (const auto& perThread : blocks)
    {
        for (const Block& block : perThread)
        {
            ASSERT_TRUE(gmem::test::CheckPattern(block.ptr, block.size, block.seed));
        }
    }
}

TEST(AtomicLinearAllocatorTest, ResetWhileInUseAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(64) std::byte buffer[256];
    AtomicLinearAllocator allocator(buffer, sizeof(buffer));

    gmem::test::ScopedAssertCatcher catcher;
    {
        AtomicLinearAllocator::UserScope scope(allocator);
        allocator.Reset(); // 使っている途中
        EXPECT_EQ(catcher.Count(), 1);
    }
    allocator.Reset(); // 使い終わった後なら問題ない
    EXPECT_EQ(catcher.Count(), 1);
}
```


**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -34,12 +34,13 @@
     <Import Project="..\Build\Common.props" />
   </ImportGroup>
   <ItemGroup>
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
+    <ClInclude Include="include\gmem\AtomicLinearAllocator.h" />
     <ClInclude Include="include\gmem\BuddyAllocator.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
@@ -63,12 +64,13 @@
   </ItemGroup>
   <ItemGroup>
     <ClInclude Include="src\BoundaryTagBlock.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
+    <ClCompile Include="src\AtomicLinearAllocator.cpp" />
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -39,12 +39,13 @@
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
+    <ClCompile Include="AtomicLinearAllocatorTests.cpp" />
     <ClCompile Include="BuddyAllocatorTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
     <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="FreeListAllocatorTests.cpp" />
     <ClCompile Include="Learning\ConcurrencyTests.cpp" />
```


`ConcurrentAllocationsNeverOverlap` は、8 スレッドで同時に 2 万回ずつ確保し、各ブロックに模様を書いてから、全スレッドが終わった後にすべての模様を確かめます。範囲が重なっていれば、後から書いたスレッドの模様で上書きされているはずです。全スレッドが一斉に始めるように、C++20 の **`std::barrier`** を使っています。`arrive_and_wait()` は、指定した数のスレッドがそろうまで待ちます。

`ConcurrentExhaustionIsSafe` は、容量を使い切るまで 8 スレッドで確保し続け、成功した回数が**ちょうど容量分**であることを確かめます。容量を超えた `fetch_add` が失敗として正しく扱われ、二重に成功したり、成功すべきものが失敗したりしないことの確認です。

## 19.6 ベンチマーク

**`Benchmarks/AtomicLinearAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/Lock.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"

#include <benchmark/benchmark.h>

#include <atomic>
#include <barrier>
#include <cstdlib>
#include <thread>
#include <vector>

using namespace gmem::literals;

namespace {

//------------------------------------------------------------------------------
// 並列のフレーム：ワーカーのスレッドが、毎フレーム一斉に 64 バイトの一時データを 4096 個ずつ確保して書き込む。
// 全ワーカーが終わったら、メインスレッドがフレームを終える（Reset）。
// 1回の繰り返しが1フレーム。ワーカーは std::barrier でフレームの始めと終わりをそろえる。
//------------------------------------------------------------------------------

constexpr int kBlocksPerWorker = 4096;
constexpr std::size_t kBlockSize = 64;

// 各方針は、フレームごとにワーカーが作る Worker を持つ。Worker の Allocate で確保し、
// EndFrame でそのワーカーのフレームを終える（malloc では自分のブロックを解放する）

// 方針 1：アトミックリニアアロケータ（全ワーカーが1つのオフセットを fetch_add する）
struct AtomicLinearStrategy
{
    AtomicLinearStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(AtomicLinearStrategy& s) noexcept : strategy(s) {}
        void* Allocate(std::size_t size) noexcept
        {
            return strategy.allocator.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        AtomicLinearStrategy& strategy;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

// 方針 2：アトミックリニアアロケータ + ワーカーごとの LocalBuffer（64KB のチャンク単位で fetch_add する）
struct AtomicLinearLocalStrategy
{
    AtomicLinearLocalStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(AtomicLinearLocalStrategy& s) noexcept : local(s.allocator) {}
        void* Allocate(std::size_t size) noexcept
        {
            return local.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        gmem::AtomicLinearAllocator::LocalBuffer local;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

// 方針 3：リニアアロケータをロックで包む
template <class Lock>
struct LockedLinearStrategy
{
    LockedLinearStrategy() : buffer(64_MiB), allocator(buffer.data(), buffer.size()) {}

    struct Worker
    {
        explicit Worker(LockedLinearStrategy& s) noexcept : strategy(s) {}
        void* Allocate(std::size_t size) noexcept
        {
            return strategy.allocator.Allocate(size);
        }
        void EndFrame(std::vector<void*>&) noexcept {}
        LockedLinearStrategy& strategy;
    };

    void EndFrame() noexcept
    {
        allocator.Reset();
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::LinearAllocator, Lock> allocator;
};

// 方針 4：malloc / free（各ワーカーが、自分の確保したブロックをフレームの終わりに解放する）
struct MallocStrategy
{
    struct Worker
    {
        explicit Worker(MallocStrategy&) noexcept {}
        void* Allocate(std::size_t size) noexcept
        {
            return std::malloc(size);
        }
        void EndFrame(std::vector<void*>& blocks) noexcept
        {
            for (void* p : blocks)
            {
                std::free(p);
            }
        }
    };

    void EndFrame() noexcept {}
};

template <class Strategy>
void BM_ParallelFrame(benchmark::State& state)
{
    const auto workerCount = static_cast<int>(state.range(0));
    Strategy strategy;
    std::barrier frameStart(workerCount + 1);
    std::barrier frameEnd(workerCount + 1);
    std::atomic<bool> stop{false};

    std::vector<std::jthread> workers;
    for (int w = 0; w < workerCount; ++w)
    {
        workers.emplace_back([&] {
            std::vector<void*> blocks(kBlocksPerWorker);
            for (;;)
            {
                frameStart.arrive_and_wait();
                if (stop.load(std::memory_order_relaxed))
                {
                    return;
                }
                typename Strategy::Worker worker(strategy);
                for (int i = 0; i < kBlocksPerWorker; ++i)
                {
                    blocks[i] = worker.Allocate(kBlockSize);
                    static_cast<std::byte*>(blocks[i])[0] = std::byte{1}; // 一時データを書く
                }
                worker.EndFrame(blocks);
                frameEnd.arrive_and_wait();
            }
        });
    }

    for (auto _ : state)
    {
        frameStart.arrive_and_wait(); // ワーカーを一斉に走らせる
        frameEnd.arrive_and_wait();   // 全員が終わるのを待つ
        strategy.EndFrame();          // フレームの区切り：誰も確保していないので Reset できる
    }

    stop.store(true, std::memory_order_relaxed);
    frameStart.arrive_and_wait();
    state.SetItemsProcessed(state.iterations() * workerCount * kBlocksPerWorker);
}

} // namespace

#define GMEM_PARALLEL_FRAME(Strategy) \
    BENCHMARK_TEMPLATE(BM_ParallelFrame, Strategy)->ArgName("workers")->Arg(1)->Arg(2)->Arg(4)->Arg(8)->UseRealTime()->Unit(benchmark::kMicrosecond)

GMEM_PARALLEL_FRAME(MallocStrategy);
GMEM_PARALLEL_FRAME(LockedLinearStrategy<gmem::SrwLock>);
GMEM_PARALLEL_FRAME(LockedLinearStrategy<gmem::SpinLockPolicy>);
GMEM_PARALLEL_FRAME(AtomicLinearStrategy);
GMEM_PARALLEL_FRAME(AtomicLinearLocalStrategy);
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
+    <ClCompile Include="AtomicLinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="BuddyAllocatorBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
     <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="FreeListAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
```


`BM_ParallelFrame` は、ジョブシステムのフレームを真似たベンチマークです。ワーカーのスレッドが、毎フレーム一斉に 64 バイトの一時データを 4096 個ずつ確保して書き込み、全員が終わったらメインスレッドがフレームを終えます（`Reset`）。ワーカーは `std::barrier` で、フレームの始めと終わりをそろえます。1回の繰り返しが1フレームです。

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="BM_ParallelFrame" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

全ワーカーの合計の、1秒あたりの確保の回数（M/s）です。

| 方針 | 1 ワーカー | 2 ワーカー | 4 ワーカー | 8 ワーカー |
|---|---|---|---|---|
| `malloc` / `free` | 39 | 67 | 114 | 164 |
| リニア + `SrwLock` | 82 | 69 | 57 | 38 |
| リニア + `SpinLock` | 75 | 46 | 29 | 18 |
| アトミックリニア（`fetch_add` を毎回） | 149 | 56 | 44 | 35 |
| **アトミックリニア + `LocalBuffer`** | **296** | **493** | **880** | **932** |

8 ワーカーでの1フレームの時間は、`malloc` が 200µs、アトミックリニア（毎回 `fetch_add`）が 933µs、`LocalBuffer` が 35µs でした。

### 結果の読み方

**1 スレッドでは、アトミックリニアはロックより約 2 倍速い。** ロックを取って放すより、`fetch_add` 1回のほうが安いからです。

**しかし、2 スレッド以上では急激に遅くなる。** 8 スレッドでは、1 スレッドの 4 分の 1 以下の合計の速さしかありません。19.4節で説明したとおり、1つの変数への `fetch_add` が、全スレッドを直列にしてしまうからです。ロックフリーや wait-free は「誰かが止まっても他が止まらない」という**進行の保証**であって、「速い」「スケールする」という保証ではありません。

**`LocalBuffer` はスレッドの数に応じて速くなる。** アトミック操作をチャンクごとに1回にすると、8 ワーカーで 932 M/s に達しました。毎回 `fetch_add` する場合の約 27 倍、`malloc` の約 5.7 倍です。4 ワーカーから 8 ワーカーで伸びが鈍っているのは、1フレームの処理が短すぎて（35µs）、フレームの始めと終わりのバリアの待ち合わせのコストが目立ってくるためです。

## 19.7 使いどころ

| 場面 | 使い方 |
|---|---|
| ジョブシステムのフレームの一時データ | フレームごとの `AtomicLinearAllocator` を1つ用意し、各ジョブは `LocalBuffer` を作って確保する |
| 複数のスレッドが結果を書き込む出力バッファ | 描画コマンドやパーティクルの生成結果など。確保の回数が少なければ、`LocalBuffer` なしでもよい |
| 並列のロード処理の一時領域 | ロードのジョブがそれぞれ一時データを確保し、ロードが終わったらまとめて `Reset` |

注意点は、リニアアロケータと同じく**デストラクタが呼ばれない**ことと、**`Reset` は全スレッドが止まっているときだけ**できることです。後者は `UserScope` で開発中に検出できます。

[第22章](chapter22.md)では、ワーカーごとに独立したフレームアロケータを持たせる、さらに単純な方法も扱います。

## まとめ

- リニアアロケータの確保を `fetch_add` 1回で行うと、ロックなしで、待ちもなく（wait-free）確保できる
- 大きさを 16 の倍数に切り上げてオフセットを常にそろえ、大きなアライメントは余分に確保してその中でそろえる
- 容量を超えた `fetch_add` は戻さない。以後の確保はすべて失敗する
- `Reset` は全スレッドが止まっているときだけ。`UserScope` で使っているスレッドを数えて、違反を検出する
- 1つの変数への `fetch_add` は、ロックがなくても全スレッドを直列にする。8 スレッドではロックで守った場合と同じくらい遅かった
- 各スレッドがチャンクをまとめて受け取り、その中ではアトミック操作なしで切り出す `LocalBuffer` にすると、スレッドの数に応じて速くなった（8 ワーカーで `malloc` の約 5.7 倍）
