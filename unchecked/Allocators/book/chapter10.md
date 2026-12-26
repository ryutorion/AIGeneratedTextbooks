# 第10章 フレームアロケータとダブルバッファアロケータ

[← 前章：ダブルエンドスタックアロケータ](chapter09.md) ｜ [目次へ戻る](README.md) ｜ [次章：プールアロケータ →](chapter11.md)

ゲームは、同じ処理を1秒間に何十回も繰り返すプログラムです。1回分の処理を**フレーム**と呼びます。フレームの中では、描画コマンド、カリングの結果、衝突判定の候補、一時的な配列など、**そのフレームの間だけ使うデータ**が大量に作られます。

[第1章](chapter01.md)の寿命の分類でいう「フレーム単位」のデータです。これらは、フレームの終わり（または次のフレームの始め）にまとめて捨てられます。本章では、この寿命に特化した**フレームアロケータ**を作ります。中身は[第7章](chapter07.md)のリニアアロケータそのものですが、「フレームの区切りで切り替える」という仕組みを加えることで、ゲームループに自然に組み込めるようにします。

さらに、**前のフレームのデータを、もう1フレームだけ残したい**という、ゲームでよくある要求に応える**ダブルバッファアロケータ**、そして GPU が数フレーム遅れてデータを読む場合の **N バッファ化**へと広げていきます。

## 10.1 フレーム単位でリセットするアロケータ

最も単純なフレームアロケータは、リニアアロケータを1つ用意して、フレームの始めに `Reset` するものです。

```cpp
gmem::LinearAllocator frame(*frameRegion);

while (running)
{
    frame.Reset(); // 前のフレームのデータをまとめて捨てる
    Update(frame);
    Render(frame);
}
```

これで十分な場面も多いのですが、実際のエンジンでは、次の問題にぶつかります。

**前のフレームのデータを読みたい。** 多くのエンジンは、ゲームロジックのスレッドと描画のスレッドを並行して動かします。ロジックがフレーム N を計算している間に、描画スレッドはフレーム N-1 の結果を描画します。描画スレッドが読んでいる最中に、ロジックがそのデータを `Reset` で捨ててしまうと、描画スレッドは壊れたデータを読むことになります。

前のフレームとの差分を計算する処理（速度の計算、モーションブラーのための前フレームの位置など）も、前のフレームのデータを必要とします。

## 10.2 ダブルバッファ：前のフレームのデータを1フレーム延命する

解決策は、リニアアロケータを**2つ**用意して、フレームごとに交互に使うことです。

```text
フレーム 0: [バッファ A に書く]   [バッファ B は空]
フレーム 1: [バッファ A は読める] [バッファ B に書く]
フレーム 2: [バッファ A に書く（フレーム 0 のデータは捨てる）] [バッファ B は読める]
フレーム 3: [バッファ A は読める] [バッファ B に書く（フレーム 1 のデータは捨てる）]
```

フレームの始めに、次に使うバッファだけを `Reset` します。今のフレームのデータと、1つ前のフレームのデータは、常に両方とも生きています。これが**ダブルバッファアロケータ**です。描画のダブルバッファ（画面の表と裏を交互に使う）と同じ考え方です。

## 10.3 N バッファ化と GPU との同期

GPU は、CPU が作った描画コマンドや定数バッファを、さらに遅れて読みます。CPU がフレーム N のコマンドを作っている間に、GPU はフレーム N-1 や N-2 のコマンドを実行している、ということが普通に起きます。この「CPU が GPU より何フレーム先行してよいか」を、**フレームの先行数**（frames in flight）と呼びます。

GPU に渡すデータをフレームアロケータで確保する場合、バッファの数は先行数より多くする必要があります。先行数が 2 なら、3 つのバッファ（トリプルバッファ）が必要です。そして、あるバッファを使い回す前に、**そのバッファを使ったフレームを GPU が読み終えたことを確かめる**必要があります。Direct3D 12 や Vulkan では、フェンスという仕組みで GPU の進み具合を知ることができます。

本章のアロケータは、バッファの数を 1 〜 4 から選べるようにし、「次に使い回すバッファが、何番目のフレームで使われたものか」を `RecycledFrameNumber()` で教えます。エンジンは、`BeginFrame()` を呼ぶ前に、そのフレームの完了をフェンスで待ちます。

```cpp
while (running)
{
    if (auto recycled = frames.RecycledFrameNumber())
    {
        gpuFence.WaitUntilCompleted(*recycled); // そのフレームを GPU が読み終えるまで待つ
    }
    frames.BeginFrame();
    BuildCommands(frames);
    Submit(frames.FrameNumber());
}
```

アロケータ自身は GPU のことを知りません。待つ処理は API ごとに違うので、アロケータは「何を待てばよいか」という情報だけを提供し、待つのはエンジンの責任にしました。こうしておけば、アロケータを GPU の API に依存させずに済み、単体テストも簡単に書けます。

## 10.4 実装

**`Allocators/include/gmem/FrameAllocator.h`**（新規）

```cpp
#pragma once

#include "gmem/LinearAllocator.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// FrameAllocator
//   フレームごとに一括で解放するアロケータ。メモリを frameCount 個のバッファに分け、
//   フレームごとに使うバッファを切り替える。
//   - frameCount = 1：シングルバッファ。BeginFrame で前のフレームのデータが消える
//   - frameCount = 2：ダブルバッファ。前のフレームのデータは、もう1フレーム生き残る
//   - frameCount = N：N フレーム分のデータが同時に生きている（GPU が遅れて読む場合など）
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class FrameAllocator
{
public:
    static constexpr std::uint32_t kMaxFrameCount = 4;

    FrameAllocator() noexcept = default;

    // buffer を frameCount 個に等分して使う。バッファはアロケータより長く生きること
    FrameAllocator(void* buffer, std::size_t size, std::uint32_t frameCount) noexcept;

    // 領域を frameCount 個に等分して使う。全体がコミット済みの領域（Upfront）を渡すこと
    FrameAllocator(ArenaRegion& region, std::uint32_t frameCount) noexcept;

    FrameAllocator(FrameAllocator&&) noexcept = default;
    FrameAllocator& operator=(FrameAllocator&&) noexcept = default;
    FrameAllocator(const FrameAllocator&) = delete;
    FrameAllocator& operator=(const FrameAllocator&) = delete;

    // 今のフレームのバッファから確保する
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_buffers[m_current].Allocate(size, alignment);
    }

    // 個別の解放はできないので何もしない。他のアロケータのポインタを渡すとアサートに失敗する
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保した、生きているメモリではありません");
    }

    // ptr が、まだ生きているフレームのデータなら true
    [[nodiscard]] bool Owns(const void* ptr) const noexcept;

    // 新しいフレームを始める。次のバッファに切り替え、その中身（frameCount フレーム前のデータ）を捨てる。
    // GPU などが古いフレームのデータを読んでいるなら、呼ぶ前に RecycledFrameNumber() の
    // フレームの処理が終わっていることを確かめること。
    void BeginFrame() noexcept;

    // 次の BeginFrame で捨てられるデータが、何番目のフレームのものか。
    // 次に使うバッファがまだ一度も使われていなければ std::nullopt（待つ必要がない）
    [[nodiscard]] std::optional<std::uint64_t> RecycledFrameNumber() const noexcept
    {
        const std::uint64_t nextFrame = m_frameNumber + 1;
        if (nextFrame < m_frameCount)
        {
            return std::nullopt;
        }
        return nextFrame - m_frameCount;
    }

    // すべてのバッファを空にする（ロード画面への切り替えなど）。フレーム番号は変えない
    void Reset() noexcept;

    // 0 から始まり、BeginFrame のたびに 1 増える
    [[nodiscard]] std::uint64_t FrameNumber() const noexcept
    {
        return m_frameNumber;
    }

    [[nodiscard]] std::uint32_t FrameCount() const noexcept
    {
        return m_frameCount;
    }

    // 1フレームで使える容量
    [[nodiscard]] std::size_t CapacityPerFrame() const noexcept
    {
        return m_buffers[0].Capacity();
    }

    // 今のフレームで使っているバイト数
    [[nodiscard]] std::size_t UsedThisFrame() const noexcept
    {
        return m_buffers[m_current].Used();
    }

    // これまでのフレームで最も多く使ったバイト数。1フレームの予算を決める目安
    [[nodiscard]] std::size_t PeakPerFrame() const noexcept;

private:
    std::array<LinearAllocator, kMaxFrameCount> m_buffers{};
    std::uint32_t m_frameCount = 1;
    std::uint32_t m_current = 0;   // 今のフレームのバッファの番号
    std::uint64_t m_frameNumber = 0;
};

} // namespace gmem
```


**`Allocators/src/FrameAllocator.cpp`**（新規）

```cpp
#include "gmem/FrameAllocator.h"

#include "gmem/MemoryArena.h"

#include <algorithm>

namespace gmem {

FrameAllocator::FrameAllocator(void* buffer, std::size_t size, std::uint32_t frameCount) noexcept
    : m_frameCount(frameCount)
{
    GMEM_ASSERT(frameCount >= 1 && frameCount <= kMaxFrameCount, "frameCount は 1 以上 kMaxFrameCount 以下");
    GMEM_ASSERT(buffer != nullptr || size == 0, "バッファが nullptr です");
    m_frameCount = std::clamp(frameCount, 1u, kMaxFrameCount);

    // 各バッファの先頭をキャッシュラインにそろえる。
    // 別々のスレッドが別々のフレームのバッファに触っても、キャッシュラインを共有しないようにする
    auto* begin = static_cast<std::byte*>(buffer);
    std::byte* alignedBegin = AlignUp(begin, kCacheLineSize);
    const auto padding = static_cast<std::size_t>(alignedBegin - begin);
    const std::size_t usable = size > padding ? size - padding : 0;
    const std::size_t perFrame = AlignDown(usable / m_frameCount, kCacheLineSize);

    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        m_buffers[i] = LinearAllocator(alignedBegin + i * perFrame, perFrame);
    }
}

FrameAllocator::FrameAllocator(ArenaRegion& region, std::uint32_t frameCount) noexcept
    : FrameAllocator(region.Base(), region.Size(), frameCount)
{
    GMEM_ASSERT(region.CommittedSize() == region.Size(),
                "FrameAllocator には全体がコミット済みの領域（Upfront）を渡すこと");
}

bool FrameAllocator::Owns(const void* ptr) const noexcept
{
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        if (m_buffers[i].Owns(ptr))
        {
            return true;
        }
    }
    return false;
}

void FrameAllocator::BeginFrame() noexcept
{
    ++m_frameNumber;
    m_current = (m_current + 1) % m_frameCount;
    m_buffers[m_current].Reset(); // frameCount フレーム前のデータを捨てる
}

void FrameAllocator::Reset() noexcept
{
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        m_buffers[i].Reset();
    }
}

std::size_t FrameAllocator::PeakPerFrame() const noexcept
{
    std::size_t peak = 0;
    for (std::uint32_t i = 0; i < m_frameCount; ++i)
    {
        peak = std::max(peak, m_buffers[i].PeakUsed());
    }
    return peak;
}

} // namespace gmem
```


### 構造

`FrameAllocator` は、`LinearAllocator` の固定長の配列（最大 4 個）と、今のバッファの番号、フレーム番号だけを持ちます。

- `Allocate` は、今のバッファの `LinearAllocator` に転送するだけです。ヘッダの中のインライン関数なので、リニアアロケータとほぼ同じ速さで確保できます
- `BeginFrame` は、フレーム番号を1つ進め、次のバッファに切り替えて `Reset` します。`Reset` されるバッファには、`frameCount` フレーム前のデータが入っています
- `Owns` は、**すべてのバッファ**を調べます。前のフレームのデータもまだ生きているからです。`Deallocate` はこれを使って、捨てられたフレームのポインタが渡されたことを検出します

### メモリの分け方

コンストラクタは、受け取ったメモリを `frameCount` 個に等分します。このとき、各バッファの先頭を**キャッシュライン（64 バイト）にそろえて**います。ゲームロジックのスレッドが今のバッファに書き込み、描画スレッドが前のバッファを読むとき、2つのバッファの境目が同じキャッシュラインに乗っていると、[第3章](chapter03.md)で触れたフォールスシェアリングが起きるからです。

領域を受け取るコンストラクタは、第9章と同じく、全体がコミット済みであることをアサートで確かめます。2番目以降のバッファは領域の途中から始まるので、先頭からコミットする `OnDemand` の領域とは相性がよくありません。

### `RecycledFrameNumber`

`BeginFrame` を呼ぶと、フレーム `FrameNumber() + 1` が始まり、そのフレームは `frameCount` フレーム前と同じバッファを使います。したがって、捨てられるデータのフレーム番号は `FrameNumber() + 1 - frameCount` です。

最初の数フレームでは、次に使うバッファはまだ一度も使われていないので、待つべきフレームがありません。このとき、引き算をそのまま行うと、符号なし整数のアンダーフローで巨大な値になってしまいます。そこで戻り値を `std::optional<std::uint64_t>` にして、「待つ必要がない」ことを `std::nullopt` で表しました。番号の代わりに「特別な値（-1 など）」を返す方法もありますが、`std::optional` なら、呼び出し側が値の有無を確かめ忘れにくくなります。

### Debug での埋め尽くし

`BeginFrame` でバッファを `Reset` すると、[第7章](chapter07.md)のリニアアロケータの機能で、Debug 構成ではバッファの中身が `0xDD` で埋められます。ダブルバッファでは「1フレーム前のデータは読めるが、2フレーム前のデータは読めない」という規則があり、これを破るバグは見つけにくいのですが、`0xDD` で埋められていれば、2フレーム前のデータを読んだ瞬間にゴミの値が出てくるので、すぐに気づけます。

## 10.5 テスト

### プロジェクトへの追加

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -37,24 +37,26 @@
     <ClInclude Include="include\gmem\Alignment.h" />
     <ClInclude Include="include\gmem\Allocator.h" />
     <ClInclude Include="include\gmem\Assert.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
+    <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
     <ClInclude Include="include\gmem\SizeLiterals.h" />
     <ClInclude Include="include\gmem\StackAllocator.h" />
     <ClInclude Include="include\gmem\Version.h" />
     <ClInclude Include="include\gmem\VirtualMemory.h" />
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
+    <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\Version.cpp" />
     <ClCompile Include="src\VirtualMemory.cpp" />
   </ItemGroup>
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -41,12 +41,13 @@
   <ItemGroup>
     <ClCompile Include="AlignmentTests.cpp" />
     <ClCompile Include="AllocatorTests.cpp" />
     <ClCompile Include="AssertTests.cpp" />
     <ClCompile Include="DeathTests.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorTests.cpp" />
+    <ClCompile Include="FrameAllocatorTests.cpp" />
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
```


### テストコード

**`Tests/FrameAllocatorTests.cpp`**（新規）

```cpp
#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/FrameAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <deque>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::FrameAllocator>);
static_assert(gmem::OwningAllocator<gmem::FrameAllocator>);
static_assert(gmem::ResettableAllocator<gmem::FrameAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

template <std::uint32_t FrameCount>
struct FrameEnv
{
    static constexpr bool kCanDeallocate = false;
    static constexpr std::size_t kMaxAlignment = 4096;
    static constexpr std::size_t kCapacity = 1_MiB; // 1フレームあたり

    FrameEnv()
    {
        (void)arena.Initialize({.reserveSize = 16_MiB});
        region = *arena.CreateRegion({.name = "Frame", .size = kCapacity * FrameCount});
        allocator = gmem::FrameAllocator(*region, FrameCount);
    }

    gmem::FrameAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FrameAllocator allocator;
};

using FrameEnvs = ::testing::Types<FrameEnv<1>, FrameEnv<2>, FrameEnv<3>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Frame, AllocatorConformanceTest, FrameEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// フレームアロケータ固有のテスト
//------------------------------------------------------------------------------

namespace {

class FrameAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[4096]{};
};

} // namespace

TEST_F(FrameAllocatorTest, BufferIsSplitEvenlyAndCacheLineAligned)
{
    gmem::FrameAllocator allocator(m_buffer + 8, sizeof(m_buffer) - 8, 3);

    // 先頭をキャッシュラインにそろえた残り（4096 - 64）を 3 等分し、64 の倍数に切り下げる
    EXPECT_EQ(allocator.CapacityPerFrame(), 1344u);

    void* frame0 = allocator.Allocate(1, 1);
    allocator.BeginFrame();
    void* frame1 = allocator.Allocate(1, 1);
    allocator.BeginFrame();
    void* frame2 = allocator.Allocate(1, 1);

    EXPECT_EQ(frame0, m_buffer + 64);
    EXPECT_TRUE(gmem::IsAligned(frame1, gmem::kCacheLineSize));
    EXPECT_EQ(static_cast<std::byte*>(frame1) - static_cast<std::byte*>(frame0), 1344);
    EXPECT_EQ(static_cast<std::byte*>(frame2) - static_cast<std::byte*>(frame1), 1344);
}

TEST_F(FrameAllocatorTest, SingleBufferReusesMemoryEveryFrame)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 1);
    void* first = allocator.Allocate(64);

    allocator.BeginFrame();
    EXPECT_FALSE(allocator.Owns(first)); // 前のフレームのデータはもう生きていない
    EXPECT_EQ(allocator.Allocate(64), first);
}

TEST_F(FrameAllocatorTest, DoubleBufferKeepsPreviousFrameAlive)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);

    auto* frame0 = static_cast<int*>(allocator.Allocate(sizeof(int)));
    *frame0 = 100;

    allocator.BeginFrame(); // フレーム 1
    auto* frame1 = static_cast<int*>(allocator.Allocate(sizeof(int)));
    *frame1 = 200;
    EXPECT_NE(frame1, frame0);
    EXPECT_TRUE(allocator.Owns(frame0)); // 前のフレームのデータはまだ読める
    EXPECT_EQ(*frame0, 100);

    allocator.BeginFrame(); // フレーム 2：フレーム 0 のバッファを使い回す
    EXPECT_FALSE(allocator.Owns(frame0));
    EXPECT_TRUE(allocator.Owns(frame1));
    EXPECT_EQ(allocator.Allocate(sizeof(int)), frame0);
}

TEST_F(FrameAllocatorTest, FrameNumberAndRecycledFrame)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 3);

    EXPECT_EQ(allocator.FrameNumber(), 0u);
    EXPECT_FALSE(allocator.RecycledFrameNumber().has_value()); // フレーム 1 のバッファは未使用
    allocator.BeginFrame();
    EXPECT_FALSE(allocator.RecycledFrameNumber().has_value()); // フレーム 2 のバッファも未使用
    allocator.BeginFrame();
    EXPECT_EQ(allocator.FrameNumber(), 2u);
    EXPECT_EQ(allocator.RecycledFrameNumber(), 0u); // フレーム 3 はフレーム 0 のバッファを使い回す
    allocator.BeginFrame();
    EXPECT_EQ(allocator.RecycledFrameNumber(), 1u);
}

TEST_F(FrameAllocatorTest, ExhaustionIsPerFrame)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);
    ASSERT_NE(allocator.Allocate(allocator.CapacityPerFrame(), 1), nullptr);
    EXPECT_EQ(allocator.Allocate(1, 1), nullptr); // このフレームの予算を使い切った

    allocator.BeginFrame();
    EXPECT_NE(allocator.Allocate(1, 1), nullptr); // 次のフレームは別の予算
}

TEST_F(FrameAllocatorTest, PeakPerFrame)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);
    ASSERT_NE(allocator.Allocate(300, 1), nullptr);
    allocator.BeginFrame();
    ASSERT_NE(allocator.Allocate(700, 1), nullptr);
    allocator.BeginFrame();
    ASSERT_NE(allocator.Allocate(100, 1), nullptr);

    EXPECT_EQ(allocator.UsedThisFrame(), 100u);
    EXPECT_EQ(allocator.PeakPerFrame(), 700u);
}

TEST_F(FrameAllocatorTest, ResetClearsAllFrames)
{
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);
    void* a = allocator.Allocate(16);
    allocator.BeginFrame();
    void* b = allocator.Allocate(16);

    allocator.Reset();
    EXPECT_FALSE(allocator.Owns(a));
    EXPECT_FALSE(allocator.Owns(b));
    EXPECT_EQ(allocator.FrameNumber(), 1u); // フレーム番号は変わらない
}

TEST_F(FrameAllocatorTest, RecycledFrameIsFilledInDebug)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 2);
    auto* p = static_cast<std::byte*>(allocator.Allocate(16));
    allocator.BeginFrame();
    EXPECT_EQ(p[0], gmem::kAllocatedFill); // 1フレームはそのまま
    allocator.BeginFrame();
    EXPECT_EQ(p[0], gmem::kFreedFill); // 使い回すときに埋められる
#endif
}

TEST_F(FrameAllocatorTest, DeallocateOfExpiredDataAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::FrameAllocator allocator(m_buffer, sizeof(m_buffer), 1);
    void* p = allocator.Allocate(16);
    allocator.BeginFrame();

    gmem::test::ScopedAssertCatcher catcher;
    allocator.Deallocate(p); // もう生きていないフレームのデータ
    EXPECT_EQ(catcher.Count(), 1);
}

TEST(FrameAllocatorDeathTest, InvalidFrameCountAborts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    alignas(64) std::byte buffer[1024];
    EXPECT_DEATH(gmem::FrameAllocator(buffer, sizeof(buffer), 0), "frameCount");
    EXPECT_DEATH(gmem::FrameAllocator(buffer, sizeof(buffer), 5), "frameCount");
}

//------------------------------------------------------------------------------
// ゲームでの使い方：GPU が 2 フレーム遅れて描画コマンドを読む
//------------------------------------------------------------------------------

namespace {

// 描画コマンドを受け取り、submitDelay フレーム後に読む（実行する）偽の GPU
class FakeGpu
{
public:
    explicit FakeGpu(std::uint64_t submitDelay) : m_delay(submitDelay) {}

    void Submit(std::uint64_t frame, const std::uint32_t* commands, std::uint32_t count)
    {
        m_queue.push_back({frame, commands, count});
    }

    // CPU のフレームが進むたびに呼ぶ。遅れて届いたコマンドを読み、中身が正しいか確かめる
    void Tick(std::uint64_t cpuFrame)
    {
        while (!m_queue.empty() && m_queue.front().frame + m_delay <= cpuFrame)
        {
            const Submission& s = m_queue.front();
            for (std::uint32_t i = 0; i < s.count; ++i)
            {
                if (s.commands[i] != static_cast<std::uint32_t>(s.frame * 1000 + i))
                {
                    ++corrupted;
                }
            }
            m_completedFrame = s.frame;
            m_queue.pop_front();
        }
    }

    [[nodiscard]] std::uint64_t CompletedFrame() const
    {
        return m_completedFrame;
    }

    int corrupted = 0;

private:
    struct Submission
    {
        std::uint64_t frame;
        const std::uint32_t* commands;
        std::uint32_t count;
    };
    std::uint64_t m_delay;
    std::uint64_t m_completedFrame = 0;
    std::deque<Submission> m_queue;
};

} // namespace

TEST(FrameAllocatorUsageTest, TripleBufferingWithLaggingGpu)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 4_MiB}).has_value());
    gmem::FrameAllocator frames(*(*arena.CreateRegion({.name = "RenderFrames", .size = 3 * 64_KiB})), 3);
    FakeGpu gpu(/*submitDelay=*/2);

    for (int frame = 0; frame < 20; ++frame)
    {
        if (frame > 0)
        {
            // 使い回すバッファのフレームを、GPU が読み終えているか確かめてから切り替える
            const auto recycled = frames.RecycledFrameNumber();
            ASSERT_TRUE(!recycled.has_value() || gpu.CompletedFrame() >= *recycled);
            frames.BeginFrame();
        }

        constexpr std::uint32_t kCommandCount = 256;
        auto* commands = static_cast<std::uint32_t*>(frames.Allocate(kCommandCount * sizeof(std::uint32_t)));
        ASSERT_NE(commands, nullptr);
        for (std::uint32_t i = 0; i < kCommandCount; ++i)
        {
            commands[i] = static_cast<std::uint32_t>(frames.FrameNumber() * 1000 + i);
        }
        gpu.Submit(frames.FrameNumber(), commands, kCommandCount);
        gpu.Tick(frames.FrameNumber());
    }

    EXPECT_EQ(gpu.corrupted, 0); // GPU が読む前に上書きされたコマンドはない
}
```


共通テストは、シングル・ダブル・トリプルバッファの3種類で実行します。共通テストは1フレームの中で行われるので、どれも同じように動くはずですが、等分やアライメントの計算に誤りがあれば、容量やアライメントのテストで見つかります。

固有のテストでは、フレームの切り替えに関わる性質を確かめます。

| テスト | 確かめること |
|---|---|
| `BufferIsSplitEvenlyAndCacheLineAligned` | 先頭をキャッシュラインにそろえた残りを等分し、各バッファが 64 バイト境界から始まる |
| `SingleBufferReusesMemoryEveryFrame` | シングルバッファでは、`BeginFrame` で前のフレームのデータが消える |
| `DoubleBufferKeepsPreviousFrameAlive` | ダブルバッファでは、前のフレームのデータは読めるが、2フレーム前のデータは消える |
| `FrameNumberAndRecycledFrame` | 最初の数フレームは `nullopt`、その後は `frameCount` フレーム前の番号を返す |
| `ExhaustionIsPerFrame` | 容量はフレームごと。使い切っても、次のフレームではまた使える |
| `RecycledFrameIsFilledInDebug` | 1フレーム後はそのまま、2フレーム後に `0xDD` で埋められる |
| `InvalidFrameCountAborts` | バッファの数が 0 や 5 ならアサートで止まる |

`BufferIsSplitEvenlyAndCacheLineAligned` では、わざと 8 バイトずらしたバッファを渡しています。先頭が 64 バイト境界になるまでの 56 バイトを捨て、残りの 4032 バイトを 3 等分して 1344 バイト（64 の倍数）ずつ使います。

### 偽の GPU を使ったテスト

`TripleBufferingWithLaggingGpu` は、10.3節の同期の考え方が正しいことを確かめるテストです。本物の GPU の代わりに、2フレーム遅れてコマンドを読む `FakeGpu` クラスを作りました。

1. CPU は毎フレーム、フレーム番号から決まる値を書いたコマンドを作り、`FakeGpu` に渡す
2. `FakeGpu` は2フレーム後にコマンドを読み、値が正しいかを確かめる（上書きされていたら `corrupted` を数える）
3. CPU は `BeginFrame` の前に、`RecycledFrameNumber()` のフレームを GPU が読み終えていることを確かめる

トリプルバッファなら、2フレーム遅れて読んでもデータが壊れないことが確かめられます。試しにバッファの数を 2 にすると、`ASSERT_TRUE` の確認に失敗します。「GPU がまだ読んでいないバッファを使い回そうとしている」ことを、テストが検出してくれるわけです。

外部の装置（GPU、ネットワーク、ファイル）とのやりとりを含む処理は、このように**偽物**（フェイク）に置き換えると、単体テストで確かめられるようになります。

## 10.6 ベンチマーク

**`Benchmarks/FrameAllocatorBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/FrameAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <cstdint>
#include <cstdlib>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

struct DoubleBufferedEnv
{
    DoubleBufferedEnv()
    {
        (void)arena.Initialize({.reserveSize = 64_MiB});
        region = *arena.CreateRegion({.name = "Frames", .size = 2 * 16_MiB, .prefault = true});
        allocator = gmem::FrameAllocator(*region, 2);
    }

    gmem::FrameAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::FrameAllocator allocator;
};

//------------------------------------------------------------------------------
// ダブルバッファのフレームループ：
//   毎フレーム kBlocksPerFrame 個のブロックを確保して書き込み、
//   前のフレームのブロックを読む（描画スレッドが1フレーム遅れて読むのを真似る）。
//   データは2フレーム生きる。
//------------------------------------------------------------------------------

constexpr std::size_t kBlocksPerFrame = 10'000;

const std::vector<std::uint32_t>& GetFrameSizes()
{
    static const std::vector<std::uint32_t> sizes = [] {
        std::vector<std::uint32_t> result(kBlocksPerFrame);
        std::mt19937 rng(5);
        for (auto& size : result)
        {
            size = gmem::bench::SampleGameLikeSize(rng);
        }
        return result;
    }();
    return sizes;
}

// 前のフレームのブロックの先頭を読んで合計する
std::uint64_t ReadPreviousFrame(const std::vector<void*>& blocks)
{
    std::uint64_t sum = 0;
    for (const void* block : blocks)
    {
        if (block != nullptr)
        {
            sum += static_cast<std::uint64_t>(*static_cast<const std::byte*>(block));
        }
    }
    return sum;
}

void BM_DoubleBufferedFrame_Malloc(benchmark::State& state)
{
    const auto& sizes = GetFrameSizes();
    std::vector<void*> frames[2] = {std::vector<void*>(kBlocksPerFrame, nullptr),
                                    std::vector<void*>(kBlocksPerFrame, nullptr)};
    std::size_t current = 0;

    for (auto _ : state)
    {
        // 新しいフレーム：2フレーム前のブロックを1つずつ解放する
        current ^= 1;
        for (void*& block : frames[current])
        {
            std::free(block);
            block = nullptr;
        }

        for (std::size_t i = 0; i < kBlocksPerFrame; ++i)
        {
            frames[current][i] = std::malloc(sizes[i]);
            *static_cast<std::byte*>(frames[current][i]) = std::byte{1};
        }
        benchmark::DoNotOptimize(ReadPreviousFrame(frames[current ^ 1]));
    }
    for (auto& frame : frames)
    {
        for (void* block : frame)
        {
            std::free(block);
        }
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kBlocksPerFrame));
}
BENCHMARK(BM_DoubleBufferedFrame_Malloc)->Unit(benchmark::kMicrosecond);

void BM_DoubleBufferedFrame_FrameAllocator(benchmark::State& state)
{
    const auto& sizes = GetFrameSizes();
    DoubleBufferedEnv env;
    gmem::FrameAllocator& frames = env.Get();
    std::vector<void*> blocks[2] = {std::vector<void*>(kBlocksPerFrame, nullptr),
                                    std::vector<void*>(kBlocksPerFrame, nullptr)};
    std::size_t current = 0;

    for (auto _ : state)
    {
        // 新しいフレーム：2フレーム前のデータはまとめて捨てられる
        frames.BeginFrame();
        current ^= 1;

        for (std::size_t i = 0; i < kBlocksPerFrame; ++i)
        {
            blocks[current][i] = frames.Allocate(sizes[i]);
            *static_cast<std::byte*>(blocks[current][i]) = std::byte{1};
        }
        benchmark::DoNotOptimize(ReadPreviousFrame(blocks[current ^ 1]));
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kBlocksPerFrame));
    state.counters["PeakPerFrameKiB"] = static_cast<double>(frames.PeakPerFrame()) / 1024.0;
}
BENCHMARK(BM_DoubleBufferedFrame_FrameAllocator)->Unit(benchmark::kMicrosecond);

} // namespace

using gmem::bench::BM_AllocDealloc;
BENCHMARK_TEMPLATE(BM_AllocDealloc, DoubleBufferedEnv)->Arg(64);
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -40,12 +40,13 @@
       <AdditionalDependencies>Shlwapi.lib;%(AdditionalDependencies)</AdditionalDependencies>
     </Link>
   </ItemDefinitionGroup>
   <ItemGroup>
     <ClCompile Include="BaselineBenchmarks.cpp" />
     <ClCompile Include="DoubleEndedStackAllocatorBenchmarks.cpp" />
+    <ClCompile Include="FrameAllocatorBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
   </ItemGroup>
```


`BM_DoubleBufferedFrame_*` は、ダブルバッファのフレームループを真似たものです。毎フレーム、ゲームらしい大きさのブロックを1万個確保して書き込み、前のフレームのブロックを読みます。データは2フレーム生きます。

- `Malloc`：フレームの始めに、2フレーム前のブロックを1つずつ `free` してから、新しいブロックを `malloc` する
- `FrameAllocator`：`BeginFrame` で2フレーム前のデータをまとめて捨ててから、新しいブロックを確保する

### 結果

```powershell
.\Out\bin\x64\Release\Benchmarks.exe --benchmark_filter="DoubleBufferedFrame" --benchmark_repetitions=5
```

5回の繰り返しのそれぞれの結果です。

```text
BM_DoubleBufferedFrame_Malloc                       420 us          418 us         1606 items_per_second=23.9033M/s
BM_DoubleBufferedFrame_Malloc                       409 us          399 us         1606 items_per_second=25.0693M/s
BM_DoubleBufferedFrame_Malloc                       412 us          409 us         1606 items_per_second=24.4724M/s
BM_DoubleBufferedFrame_Malloc                       536 us          516 us         1606 items_per_second=19.3932M/s
BM_DoubleBufferedFrame_Malloc                       963 us          915 us         1606 items_per_second=10.9345M/s
BM_DoubleBufferedFrame_FrameAllocator              69.5 us         60.9 us        10000 PeakPerFrameKiB=6.28747k items_per_second=164.103M/s
BM_DoubleBufferedFrame_FrameAllocator              66.2 us         62.5 us        10000 PeakPerFrameKiB=6.28747k items_per_second=160M/s
BM_DoubleBufferedFrame_FrameAllocator              70.0 us         65.6 us        10000 PeakPerFrameKiB=6.28747k items_per_second=152.381M/s
BM_DoubleBufferedFrame_FrameAllocator              69.9 us         65.6 us        10000 PeakPerFrameKiB=6.28747k items_per_second=152.381M/s
BM_DoubleBufferedFrame_FrameAllocator              70.1 us         65.6 us        10000 PeakPerFrameKiB=6.28747k items_per_second=152.381M/s
```

**フレームアロケータは約 6 倍速く、値が安定している。** 1フレームあたり、`malloc` は中央値で約 420µs、フレームアロケータは約 70µs でした。60fps のフレーム予算（16.6ms）に対して、`malloc` は約 2.5%、フレームアロケータは約 0.4% です。

フレームアロケータの 70µs のほとんどは、確保ではなく**メモリへの書き込み**の時間です。1フレームで約 6.3MB（`PeakPerFrameKiB`）のブロックに触るので、L2 キャッシュに収まらず、メインメモリへのアクセスが発生しています。確保そのもののコストは、`BM_AllocDealloc<DoubleBufferedEnv>/64` で測ると約 6ns でした（リニアアロケータは同じ実行で約 3.7ns。このベンチマークは毎回 `Reset` を呼ぶので、2つのバッファを空にする分と、今のバッファを選ぶ間接参照の分だけ遅くなっています）。

**`malloc` の値は、繰り返しによって2倍以上ばらつく。** 5回のうち4回目と5回目は 536µs と 963µs でした。ヒープの内部状態によって、同じ処理でも時間が大きく変わるのです。ゲームでは、ときどき遅いフレームがあることが、平均の遅さ以上に問題になります（カクつき）。フレームアロケータの値は 66〜70µs の間に収まっていて、**毎フレームの時間が予測できます**。これは、[第1章](chapter01.md)で挙げた「実行時間が一定でない」という汎用アロケータの弱点が、そのまま現れた結果です。

## 10.7 使いどころ

### 向いている場面

| データ | バッファの数 | 理由 |
|---|---|---|
| ロジックの一時データ（衝突の候補、AI の探索結果など） | 1 | フレームの中で使い終わる |
| ロジックから描画への受け渡しデータ | 2 | 描画スレッドが1フレーム遅れて読む |
| 前のフレームとの差分の計算 | 2 | 前のフレームの値が必要 |
| GPU に渡す描画コマンド、定数バッファ | フレームの先行数 + 1 | GPU が数フレーム遅れて読む |

### 注意点

- **デストラクタは呼ばれない。** リニアアロケータと同じく、トリビアルに破棄できる型だけを置きます
- **フレームをまたいで保持しない。** 生きているフレームの数を超えてポインタを保持すると、捨てられたデータを読むことになります。Debug では `0xDD` で埋められるので、気づきやすくなっています
- **1フレームの予算を測る。** `PeakPerFrame()` を開発中に記録して、領域の大きさを決めます。予算を超えると `Allocate` が `nullptr` を返すので、呼び出し側でエラーとして扱うか、[第27章](chapter27.md)で作る統計の仕組みで警告を出します
- **スレッドセーフではない。** ジョブシステムの複数のワーカーから同時に確保する場合は、[第19章](chapter19.md)のアトミックリニアアロケータや、[第22章](chapter22.md)のワーカーごとのフレームアロケータを使います

## まとめ

- フレームアロケータは、フレームの区切りでまとめて解放するリニアアロケータ。ゲームループに自然に組み込める
- バッファを2つにすると、前のフレームのデータがもう1フレーム生き残る（ダブルバッファ）。描画スレッドへの受け渡しや差分の計算に使う
- GPU が遅れて読むデータには、フレームの先行数 + 1 個のバッファを使い、使い回す前にそのフレームの完了を待つ。アロケータは `RecycledFrameNumber()` で待つべきフレームを教えるだけにして、GPU の API に依存させない
- 各バッファの先頭をキャッシュラインにそろえて、スレッド間のフォールスシェアリングを防いだ
- 偽の GPU を使って、同期の考え方を単体テストで確かめた
- `malloc` と比べて約 6 倍速く、何より毎フレームの時間が安定している
