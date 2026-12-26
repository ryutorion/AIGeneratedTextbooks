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
    EXPECT_EQ(gmem::test::PeekFreed(p, 0), gmem::kFreedFill); // 使い回すときに埋められる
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
