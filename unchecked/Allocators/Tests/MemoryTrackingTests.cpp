// 第27章 メモリトラッキングとプロファイリングのテスト

#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "../Benchmarks/AllocationTrace.h"

#include "gmem/FrameAllocationMonitor.h"
#include "gmem/FreeListAllocator.h"
#include "gmem/MallocAllocator.h"
#include "gmem/MemoryMap.h"
#include "gmem/MemoryTracking.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib> // getenv_s
#include <string>
#include <thread>
#include <vector>

using namespace gmem::literals;

// トラッキングが無効な構成では、集計を確かめるテストを飛ばす
#define GMEM_SKIP_IF_TRACKING_DISABLED()                                   \
    if constexpr (!gmem::kMemoryTrackingEnabled)                           \
    {                                                                      \
        GTEST_SKIP() << "この構成ではメモリトラッキングが無効です";        \
    }

namespace gmem::test {

//------------------------------------------------------------------------------
// TrackedAllocator も、ほかのアロケータと同じ共通テストを通る
//------------------------------------------------------------------------------

struct TrackedTlsfEnv
{
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 256;
    static constexpr std::size_t kCapacity = 1_MiB;

    TrackedTlsfEnv() : buffer(kCapacity), node("Test"), allocator(node, buffer.data(), buffer.size()) {}

    TrackedAllocator<TlsfAllocator>& Get()
    {
        return allocator;
    }

    std::vector<std::byte> buffer;
    MemoryNode node;
    TrackedAllocator<TlsfAllocator> allocator;
};

using TrackedAllocatorTypes = ::testing::Types<TrackedTlsfEnv>;
INSTANTIATE_TYPED_TEST_SUITE_P(Tracked, AllocatorConformanceTest, TrackedAllocatorTypes);

} // namespace gmem::test

namespace {

using gmem::MemoryNode;
using gmem::MemoryTag;
using gmem::TrackedAllocator;

//------------------------------------------------------------------------------
// 27.1 統計
//------------------------------------------------------------------------------

class TrackedAllocatorTest : public ::testing::Test
{
protected:
    std::vector<std::byte> m_buffer = std::vector<std::byte>(1_MiB);
    MemoryNode m_node{"Heap"};
    TrackedAllocator<gmem::TlsfAllocator> m_heap{m_node, m_buffer.data(), m_buffer.size()};
};

TEST_F(TrackedAllocatorTest, CountsBytesAndAllocations)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    void* a = m_heap.Allocate(100);
    void* b = m_heap.Allocate(200, 64);
    EXPECT_TRUE(gmem::IsAligned(b, 64));

    auto stats = m_node.Stats();
    EXPECT_EQ(stats.currentBytes, 300u); // 利用者が求めた大きさの合計（ヘッダなどは含まない）
    EXPECT_EQ(stats.currentAllocations, 2u);
    EXPECT_EQ(stats.totalAllocations, 2u);

    m_heap.Deallocate(a);
    stats = m_node.Stats();
    EXPECT_EQ(stats.currentBytes, 200u);
    EXPECT_EQ(stats.peakBytes, 300u); // ピークは下がらない
    EXPECT_EQ(stats.totalDeallocations, 1u);

    m_heap.Deallocate(b);
    EXPECT_EQ(m_node.Stats().currentBytes, 0u);
    EXPECT_EQ(m_node.Stats().currentAllocations, 0u);
}

TEST_F(TrackedAllocatorTest, CountsFailures)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    EXPECT_EQ(m_heap.Allocate(2_MiB), nullptr);
    EXPECT_EQ(m_node.Stats().failedAllocations, 1u);
    EXPECT_EQ(m_node.Stats().currentBytes, 0u);
}

TEST_F(TrackedAllocatorTest, PassesThroughWhenDisabled)
{
    if constexpr (gmem::kMemoryTrackingEnabled)
    {
        GTEST_SKIP() << "この構成ではメモリトラッキングが有効です";
    }
    else
    {
        // 無効な構成では、ヘッダも集計もない
        void* p = m_heap.Allocate(100);
        ASSERT_NE(p, nullptr);
        EXPECT_EQ(m_node.Stats().totalAllocations, 0u);
        m_heap.Deallocate(p);
    }
}

TEST(TrackedAllocatorSingleThreadTest, CountsLikeMultiThreadMode)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    std::vector<std::byte> buffer(64_KiB);
    MemoryNode node("Single", nullptr, 0, gmem::NodeThreading::SingleThread);
    TrackedAllocator<gmem::TlsfAllocator> heap(node, buffer.data(), buffer.size());
    void* a = heap.Allocate(100, gmem::kDefaultAlignment, MemoryTag::AI);
    void* b = heap.Allocate(50);
    heap.Deallocate(a);
    const auto stats = node.Stats();
    EXPECT_EQ(stats.currentBytes, 50u);
    EXPECT_EQ(stats.peakBytes, 150u);
    EXPECT_EQ(stats.currentAllocations, 1u);
    EXPECT_EQ(node.TagBreakdown()[static_cast<std::size_t>(MemoryTag::AI)].currentBytes, 0u);
    heap.Deallocate(b);
    EXPECT_EQ(node.Stats().currentBytes, 0u);
}

TEST(TrackedAllocatorThreadTest, CountersStayConsistentAcrossThreads)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    MemoryNode node("Shared");
    TrackedAllocator<gmem::MallocAllocator> heap(node); // malloc はスレッドセーフ

    constexpr int kThreads = 8;
    constexpr int kRounds = 10'000;
    std::vector<std::jthread> threads;
    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&heap, t] {
            for (int i = 0; i < kRounds; ++i)
            {
                void* p = heap.Allocate(static_cast<std::size_t>(16 + (i + t) % 64));
                heap.Deallocate(p);
            }
        });
    }
    threads.clear(); // join

    const auto stats = node.Stats();
    EXPECT_EQ(stats.currentBytes, 0u);
    EXPECT_EQ(stats.currentAllocations, 0u);
    EXPECT_EQ(stats.totalAllocations, static_cast<std::uint64_t>(kThreads) * kRounds);
    EXPECT_EQ(stats.totalDeallocations, static_cast<std::uint64_t>(kThreads) * kRounds);
}

//------------------------------------------------------------------------------
// 27.2 メモリタグ
//------------------------------------------------------------------------------

TEST(MemoryTagTest, ScopedTagNestsAndRestores)
{
    EXPECT_EQ(gmem::CurrentMemoryTag(), MemoryTag::Untagged);
    {
        gmem::ScopedMemoryTag ai(MemoryTag::AI);
        EXPECT_EQ(gmem::CurrentMemoryTag(), MemoryTag::AI);
        {
            gmem::ScopedMemoryTag audio(MemoryTag::Audio);
            EXPECT_EQ(gmem::CurrentMemoryTag(), MemoryTag::Audio);
        }
        EXPECT_EQ(gmem::CurrentMemoryTag(), MemoryTag::AI);
    }
    EXPECT_EQ(gmem::CurrentMemoryTag(), MemoryTag::Untagged);
    EXPECT_EQ(gmem::MemoryTagName(MemoryTag::Rendering), "Rendering");
}

TEST(MemoryTagTest, TagIsPerThread)
{
    gmem::ScopedMemoryTag ai(MemoryTag::AI);
    MemoryTag other = MemoryTag::Count;
    std::jthread([&other] { other = gmem::CurrentMemoryTag(); }).join();
    EXPECT_EQ(other, MemoryTag::Untagged);
}

TEST_F(TrackedAllocatorTest, BreaksDownByTag)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    void* untagged = m_heap.Allocate(10);
    void* ai = nullptr;
    void* audio = nullptr;
    {
        gmem::ScopedMemoryTag tag(MemoryTag::AI);
        ai = m_heap.Allocate(100);
        audio = m_heap.Allocate(1000, gmem::kDefaultAlignment, MemoryTag::Audio); // 明示したタグが優先
    }

    auto tags = m_node.TagBreakdown();
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::Untagged)].currentBytes, 10u);
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::AI)].currentBytes, 100u);
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::Audio)].currentBytes, 1000u);

    // 解放は、確保したときのタグから引かれる（解放するときのタグは関係ない）
    gmem::ScopedMemoryTag tag(MemoryTag::UI);
    m_heap.Deallocate(ai);
    tags = m_node.TagBreakdown();
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::AI)].currentBytes, 0u);
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::AI)].totalAllocations, 1u);
    EXPECT_EQ(tags[static_cast<std::size_t>(MemoryTag::UI)].currentBytes, 0u);

    m_heap.Deallocate(untagged);
    m_heap.Deallocate(audio);
}

//------------------------------------------------------------------------------
// 27.3 階層と予算
//------------------------------------------------------------------------------

struct BudgetRecorder
{
    static inline int calls = 0;
    static inline std::string lastName;
    static inline std::size_t lastBytes = 0;

    static void Handler(const MemoryNode& node, std::size_t currentBytes, std::size_t)
    {
        ++calls;
        lastName = std::string(node.Name());
        lastBytes = currentBytes;
    }

    BudgetRecorder()
    {
        calls = 0;
        lastName.clear();
        m_previous = gmem::SetBudgetHandler(&Handler);
    }
    ~BudgetRecorder()
    {
        gmem::SetBudgetHandler(m_previous);
    }

    gmem::BudgetHandler m_previous;
};

TEST(MemoryNodeTest, StatsIncludeChildren)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    MemoryNode root("Root");
    MemoryNode rendering("Rendering", &root);
    MemoryNode meshes("Meshes", &rendering);
    MemoryNode gameplay("Gameplay", &root);

    meshes.OnAllocate(1000, MemoryTag::Rendering);
    rendering.OnAllocate(200, MemoryTag::Rendering);
    gameplay.OnAllocate(30, MemoryTag::Gameplay);

    EXPECT_EQ(meshes.Stats().currentBytes, 1000u);
    EXPECT_EQ(rendering.SelfStats().currentBytes, 200u);
    EXPECT_EQ(rendering.Stats().currentBytes, 1200u);
    EXPECT_EQ(root.Stats().currentBytes, 1230u);
    EXPECT_EQ(root.Stats().totalAllocations, 3u);
    EXPECT_EQ(root.TagBreakdown()[static_cast<std::size_t>(MemoryTag::Rendering)].currentBytes, 1200u);

    int children = 0;
    root.ForEachChild([&children](const MemoryNode&) { ++children; });
    EXPECT_EQ(children, 2);

    meshes.OnDeallocate(1000, MemoryTag::Rendering);
    rendering.OnDeallocate(200, MemoryTag::Rendering);
    gameplay.OnDeallocate(30, MemoryTag::Gameplay);
}

TEST(MemoryNodeTest, DestroyedChildIsUnlinked)
{
    MemoryNode root("Root");
    {
        MemoryNode a("A", &root);
        MemoryNode b("B", &root);
    }
    int children = 0;
    root.ForEachChild([&children](const MemoryNode&) { ++children; });
    EXPECT_EQ(children, 0);
}

TEST(MemoryNodeTest, SelfBudgetReportsOnceWhenCrossed)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    BudgetRecorder recorder;
    MemoryNode node("Particles");
    node.SetSelfBudget(1000);

    node.OnAllocate(600, MemoryTag::Untagged);
    EXPECT_EQ(BudgetRecorder::calls, 0);
    node.OnAllocate(600, MemoryTag::Untagged); // 1200：境目をまたいだ
    EXPECT_EQ(BudgetRecorder::calls, 1);
    EXPECT_EQ(BudgetRecorder::lastName, "Particles");
    EXPECT_EQ(BudgetRecorder::lastBytes, 1200u);
    node.OnAllocate(600, MemoryTag::Untagged); // 超えたまま：知らせない
    EXPECT_EQ(BudgetRecorder::calls, 1);

    node.OnDeallocate(600, MemoryTag::Untagged);
    node.OnDeallocate(600, MemoryTag::Untagged); // 600 に戻る
    node.OnAllocate(600, MemoryTag::Untagged);   // 再び超えた
    EXPECT_EQ(BudgetRecorder::calls, 2);
    node.OnDeallocate(600, MemoryTag::Untagged);
    node.OnDeallocate(600, MemoryTag::Untagged);
}

TEST(MemoryNodeTest, CheckBudgetsFindsParentOverBudget)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    BudgetRecorder recorder;
    MemoryNode root("Root");
    MemoryNode rendering("Rendering", &root, 1000); // 子を含めて 1000 バイトまで
    MemoryNode meshes("Meshes", &rendering, 800);
    MemoryNode textures("Textures", &rendering, 800);

    meshes.OnAllocate(600, MemoryTag::Rendering);
    textures.OnAllocate(600, MemoryTag::Rendering);
    // どちらの子も予算内だが、合わせると親の予算を超える
    EXPECT_EQ(root.CheckBudgets(), 1u);
    EXPECT_EQ(BudgetRecorder::calls, 1);
    EXPECT_EQ(BudgetRecorder::lastName, "Rendering");
    EXPECT_EQ(BudgetRecorder::lastBytes, 1200u);

    textures.OnDeallocate(600, MemoryTag::Rendering);
    EXPECT_EQ(root.CheckBudgets(), 0u);
    meshes.OnDeallocate(600, MemoryTag::Rendering);
}

TEST(MemoryNodeTest, DumpWritesTree)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    MemoryNode root("Root");
    MemoryNode rendering("Rendering", &root, 1_MiB);
    rendering.OnAllocate(512_KiB, MemoryTag::Rendering);

    std::FILE* file = nullptr;
    ASSERT_EQ(tmpfile_s(&file), 0);
    gmem::DumpMemoryTree(root, file);
    gmem::DumpTagBreakdown(root, file);
    std::rewind(file);
    std::string text(4096, '\0');
    text.resize(std::fread(text.data(), 1, text.size(), file));
    std::fclose(file);

    EXPECT_NE(text.find("Root"), std::string::npos);
    EXPECT_NE(text.find("  Rendering"), std::string::npos); // 子は字下げされる
    EXPECT_NE(text.find("512.00 KB"), std::string::npos);
    EXPECT_NE(text.find("50.0%"), std::string::npos);
    rendering.OnDeallocate(512_KiB, MemoryTag::Rendering);
}

//------------------------------------------------------------------------------
// 27.4 メモリマップ
//------------------------------------------------------------------------------

TEST(MemoryMapTest, CapturesAllBlocks)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::TlsfAllocator heap(buffer.data(), buffer.size());
    std::vector<void*> blocks;
    for (int i = 0; i < 20; ++i)
    {
        blocks.push_back(heap.Allocate(1000));
    }
    for (int i = 0; i < 20; i += 2)
    {
        heap.Deallocate(blocks[static_cast<std::size_t>(i)]); // 1 つおきに解放して、穴をあける
    }

    const auto map = gmem::MemoryMap::Capture(heap);
    const auto stats = heap.GetStats();
    EXPECT_EQ(map.Capacity(), heap.Capacity());
    EXPECT_EQ(map.UsedBytes() + map.FreeBytes(), heap.Capacity()); // ブロックは隙間なく並ぶ
    EXPECT_EQ(map.FreeBlockCount(), stats.freeBlocks);
    EXPECT_EQ(map.FreeBytes(), stats.freeBytes);
    EXPECT_EQ(map.LargestFreeBlock(), stats.largestFreeBlock);
    EXPECT_DOUBLE_EQ(map.Fragmentation(), stats.Fragmentation());

    std::size_t histogramTotal = 0;
    for (std::size_t count : map.FreeSizeHistogram())
    {
        histogramTotal += count;
    }
    EXPECT_EQ(histogramTotal, stats.freeBlocks);

    const std::string text = map.RenderText(32, 4);
    EXPECT_EQ(text.size(), (32u + 1) * 4);
    EXPECT_NE(text.find('#'), std::string::npos);
    EXPECT_NE(text.find('.'), std::string::npos);

    for (int i = 1; i < 20; i += 2)
    {
        heap.Deallocate(blocks[static_cast<std::size_t>(i)]);
    }
}

TEST(MemoryMapTest, WritesBmp)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::FreeListAllocator heap(buffer.data(), buffer.size());
    void* p = heap.Allocate(10'000);
    const auto map = gmem::MemoryMap::Capture(heap);
    heap.Deallocate(p);

    char path[L_tmpnam_s];
    ASSERT_EQ(tmpnam_s(path, sizeof(path)), 0);
    ASSERT_TRUE(map.WriteBmp(path, 30, 10));
    std::FILE* file = nullptr;
    ASSERT_EQ(fopen_s(&file, path, "rb"), 0);
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fclose(file);
    std::remove(path);
    EXPECT_EQ(size, 54 + 92 * 10); // 30 ピクセル × 3 バイト = 90 → 4 の倍数の 92 バイトが 10 行
}

// ゲームを模した確保の列を半分まで流したところで、TLSF と First-Fit のメモリマップを写し取る。
// 環境変数 GMEM_DUMP_MEMORY_MAP を設定すると、文字の地図を表示し、BMP をカレントディレクトリに書く
TEST(MemoryMapTest, GameLikeTraceSnapshot)
{
    const auto trace = gmem::bench::MakeGameLikeTrace();
    std::size_t length = 0;
    char value[8]{};
    const bool dump = ::getenv_s(&length, value, sizeof(value), "GMEM_DUMP_MEMORY_MAP") == 0 && length != 0;

    auto run = [&](auto& heap, const char* name) {
        std::vector<void*> slots(4096, nullptr);
        const std::size_t half = trace.size() / 2;
        for (std::size_t i = 0; i < half; ++i)
        {
            const auto& op = trace[i];
            if (op.kind == gmem::bench::AllocationOp::Kind::Allocate)
            {
                slots[op.slot] = heap.Allocate(op.size);
                ASSERT_NE(slots[op.slot], nullptr);
            }
            else
            {
                heap.Deallocate(slots[op.slot]);
                slots[op.slot] = nullptr;
            }
        }
        const auto map = gmem::MemoryMap::Capture(heap);
        EXPECT_EQ(map.UsedBytes() + map.FreeBytes(), heap.Capacity());
        if (dump)
        {
            std::printf("%s: used %zu KB, free %zu KB in %zu blocks, largest free %zu KB, fragmentation %.3f\n", name,
                        map.UsedBytes() / 1024, map.FreeBytes() / 1024, map.FreeBlockCount(),
                        map.LargestFreeBlock() / 1024, map.Fragmentation());
            std::fputs(map.RenderText(64, 12).c_str(), stdout);
            (void)map.WriteBmp((std::string("memory_map_") + name + ".bmp").c_str(), 512, 256);
        }
        for (void* p : slots)
        {
            heap.Deallocate(p);
        }
    };

    // 生きているブロックの合計は最大で 4〜5MB ほど。余裕を持たせて 16MB の領域を使う
    std::vector<std::byte> buffer(16_MiB);
    {
        gmem::TlsfAllocator tlsf(buffer.data(), buffer.size());
        run(tlsf, "TLSF");
    }
    {
        gmem::FreeListAllocator firstFit(buffer.data(), buffer.size(), gmem::FitPolicy::FirstFit);
        run(firstFit, "FirstFit");
    }
}

//------------------------------------------------------------------------------
// 27.5 フレームごとの確保回数
//------------------------------------------------------------------------------

struct LimitRecorder
{
    static inline int calls = 0;
    static inline std::uint64_t lastFrame = 0;
    static inline std::uint64_t lastCount = 0;

    static void Handler(std::string_view, std::uint64_t frame, std::uint64_t allocations, std::uint64_t)
    {
        ++calls;
        lastFrame = frame;
        lastCount = allocations;
    }
};

TEST(FrameAllocationMonitorTest, RecordsPerFrameCountsAndReportsSpikes)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    std::vector<std::byte> buffer(1_MiB);
    MemoryNode node("Gameplay");
    TrackedAllocator<gmem::TlsfAllocator> heap(node, buffer.data(), buffer.size());

    gmem::FrameAllocationMonitor monitor;
    LimitRecorder::calls = 0;
    monitor.SetLimitHandler(&LimitRecorder::Handler);
    ASSERT_TRUE(monitor.Watch(node, 10));

    auto frame = [&](int allocations) {
        for (int i = 0; i < allocations; ++i)
        {
            heap.Deallocate(heap.Allocate(32));
        }
        monitor.EndFrame();
    };

    frame(3);
    frame(5);
    frame(50); // 急に増えたフレーム
    frame(0);

    EXPECT_EQ(monitor.FrameCount(), 4u);
    EXPECT_EQ(monitor.History(0, 0), 0u);
    EXPECT_EQ(monitor.History(0, 1), 50u);
    EXPECT_EQ(monitor.History(0, 2), 5u);
    EXPECT_EQ(monitor.History(0, 3), 3u);
    EXPECT_EQ(monitor.History(0, 4), 0u); // 履歴の外

    EXPECT_EQ(LimitRecorder::calls, 1);
    EXPECT_EQ(LimitRecorder::lastFrame, 2u);
    EXPECT_EQ(LimitRecorder::lastCount, 50u);

    const auto summary = monitor.GetSummary(0);
    EXPECT_EQ(summary.name, "Gameplay");
    EXPECT_EQ(summary.max, 50u);
    EXPECT_DOUBLE_EQ(summary.average, (3 + 5 + 50 + 0) / 4.0);
    EXPECT_EQ(summary.overLimitFrames, 1u);
}

TEST(FrameAllocationMonitorTest, HistoryWrapsAround)
{
    GMEM_SKIP_IF_TRACKING_DISABLED();
    MemoryNode node("Node");
    gmem::FrameAllocationMonitor monitor;
    ASSERT_TRUE(monitor.Watch(node));
    for (std::size_t frame = 0; frame < gmem::FrameAllocationMonitor::kHistorySize + 10; ++frame)
    {
        node.OnAllocate(1, MemoryTag::Untagged);
        node.OnDeallocate(1, MemoryTag::Untagged);
        monitor.EndFrame();
    }
    EXPECT_EQ(monitor.History(0, 0), 1u);
    EXPECT_EQ(monitor.History(0, gmem::FrameAllocationMonitor::kHistorySize - 1), 1u);
    EXPECT_EQ(monitor.GetSummary(0).max, 1u);
}

TEST(FrameAllocationMonitorTest, WatchesGlobalNew)
{
    // テストの実行ファイルでは、NewAndScopeTests.cpp でグローバルな new を置き換えている
    gmem::FrameAllocationMonitor monitor;
    ASSERT_TRUE(monitor.WatchGlobalNew());
    for (int i = 0; i < 5; ++i)
    {
        delete new int(i);
    }
    monitor.EndFrame();
    EXPECT_GE(monitor.History(0, 0), 5u);
}

} // namespace
