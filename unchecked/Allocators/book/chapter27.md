# 第27章 メモリトラッキングとプロファイリング

[← 前章：デバッグ支援機能](chapter26.md) ｜ [目次へ戻る](README.md) ｜ [次章：ゲームエンジンへの組み込み →](chapter28.md)

前章の道具は「バグ」を見つけるためのものでした。本章の道具は、**メモリの使い方**を見るためのものです。

ゲームの開発の後半になると、必ず次の質問が飛んできます。

- 「今、メモリをどこが、どれだけ使っているのか」
- 「テクスチャの予算は 1.5GB のはずなのに、なぜ 1.7GB 使っているのか」
- 「このレベルをロードすると、なぜ 200MB 増えたまま戻らないのか」
- 「フレームレートが落ちる場面で、何回メモリを確保しているのか」

答えるには、確保と解放を数え、分類し、見える形にする仕組みが必要です。本章では、次のものを作ります。

| 節 | 作るもの | 答える質問 |
|---|---|---|
| 27.1 | `MemoryNode`、`TrackedAllocator` | どれだけ使っているか、ピークはいくつか |
| 27.2 | `MemoryTag`、`ScopedMemoryTag` | 何のために使っているか |
| 27.3 | ノードのツリー、予算 | どこが予算を超えたか |
| 27.4 | `MemoryMap` | ヒープの中はどうなっているか（断片化） |
| 27.5 | `FrameAllocationMonitor` | 1 フレームに何回確保しているか |

## 27.1 アロケータ統計：使用量、ピーク、確保回数、断片化率

### 何を数えるか

アロケータごとに、最低限、次の値を数えます。

| 値 | 意味 | 使い道 |
|---|---|---|
| 使用量（current） | 今使っているバイト数 | 今の状態 |
| ピーク（peak） | 使用量の最大値 | 予算を決める。**一番大事な値** |
| 生きているブロックの数 | 確保して、まだ解放していない数 | リークの兆候 |
| 確保の回数（total） | これまでに確保した回数 | フレームあたりの回数（27.5節） |
| 失敗の回数 | `nullptr` を返した回数 | 予算不足の兆候 |
| 断片化率 | 1 − 最大の空きブロック ÷ 空きの合計 | ヒープの健康状態（27.4節） |

ピークが一番大事なのは、予算はピークで決めるものだからです。平均の使用量が 50MB でも、ボス戦の 1 フレームで 80MB 使うなら、予算は 80MB 以上必要です。

### 使用量の定義

「使用量」には、いくつかの定義があります。

1. 利用者が求めた大きさの合計（`Allocate(100)` なら 100）
2. アロケータが実際に切り出した大きさの合計（ヘッダ、詰め物、サイズクラスへの切り上げを含む）
3. アロケータが OS からコミットした大きさ

本章の `TrackedAllocator` は 1 を数えます。どのアロケータでも同じ意味になり、「誰がどれだけ求めたか」が分かるからです。2 と 1 の差はアロケータの無駄（内部断片化）、3 と 2 の差は空き（外部断片化を含む）です。2 と 3 はアロケータごとに求め方が違うので、それぞれのアロケータの統計（第12章の `FreeListStats`、第5章の `ArenaRegion::CommittedSize` など）で見ます。

### `MemoryNode`：集計の単位

**`Allocators/include/gmem/MemoryTracking.h`**（新規）

```cpp
#pragma once

#include "gmem/Allocator.h"
#include "gmem/MemoryTag.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <new>
#include <string_view>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// MemoryStats
//   ある時点の集計（MemoryNode::Stats などが返す値）
//------------------------------------------------------------------------------

struct MemoryStats
{
    std::size_t currentBytes = 0;          // 今、使っているバイト数（利用者が求めた大きさの合計）
    std::size_t peakBytes = 0;             // currentBytes の最大値
    std::size_t currentAllocations = 0;    // 今、生きているブロックの数
    std::uint64_t totalAllocations = 0;    // これまでの確保の回数
    std::uint64_t totalDeallocations = 0;  // これまでの解放の回数
    std::uint64_t failedAllocations = 0;   // 確保に失敗した回数

    MemoryStats& operator+=(const MemoryStats& other) noexcept
    {
        currentBytes += other.currentBytes;
        peakBytes += other.peakBytes; // 子の最大値の合計（同時に最大になったとは限らないので、上限の目安）
        currentAllocations += other.currentAllocations;
        totalAllocations += other.totalAllocations;
        totalDeallocations += other.totalDeallocations;
        failedAllocations += other.failedAllocations;
        return *this;
    }
};

// タグごとの集計
struct TagStats
{
    std::size_t currentBytes = 0;
    std::uint64_t totalAllocations = 0;
};

class MemoryNode;

// ノードのカウンタを、どのスレッドから更新するか
enum class NodeThreading : std::uint8_t
{
    MultiThread,  // 複数のスレッドから更新する（アトミックな加算を使う）
    SingleThread, // 1 つのスレッドだけが更新する（読み出しと書き込みに分けた、安い更新を使う）
};

// 予算を超えたときに呼ばれる関数。currentBytes は超えた時点の使用量
using BudgetHandler = void (*)(const MemoryNode& node, std::size_t currentBytes, std::size_t budget);

// 予算の超過を知らせる関数を差し替える。前の関数を返す。nullptr なら標準の関数（標準エラー出力に書く）
BudgetHandler SetBudgetHandler(BudgetHandler handler) noexcept;

//------------------------------------------------------------------------------
// MemoryNode
//   メモリの使用量を集計する単位。親子でつながり、ツリー（アロケータ階層）を作る。
//
//   Root ── Rendering ── RenderFrame
//        │            └─ MeshHeap
//        └─ Gameplay ── EntityPool
//
//   - 確保と解放のたびに、そのノード自身のカウンタだけを更新する（親へは伝えない）。
//     すべての確保で根のカウンタを更新すると、複数のスレッドが同じキャッシュラインを奪い合うから
//   - 子を含めた合計（Stats）は、読むときに子をたどって足す
//   - 自分の予算（selfBudget の確認は確保のたび）と、子を含めた予算（CheckBudgets で確認）を持てる
//   ツリーの組み立て（コンストラクタとデストラクタ）は、起動時と終了時にメインスレッドで行うこと。
//   カウンタの更新（OnAllocate など）は、MultiThread ならどのスレッドからでもよい。
//   SingleThread なら 1 つのスレッドだけから行うこと（読み出し（Stats など）は、どのスレッドからでもよい）。
//------------------------------------------------------------------------------

class MemoryNode
{
public:
    // budget は子を含めた予算（0 なら予算なし）
    explicit MemoryNode(std::string_view name, MemoryNode* parent = nullptr, std::size_t budget = 0,
                        NodeThreading threading = NodeThreading::MultiThread) noexcept;
    ~MemoryNode();

    MemoryNode(const MemoryNode&) = delete;
    MemoryNode& operator=(const MemoryNode&) = delete;

    // カウンタの更新（TrackedAllocator が呼ぶ）
    void OnAllocate(std::size_t bytes, MemoryTag tag) noexcept;
    void OnDeallocate(std::size_t bytes, MemoryTag tag) noexcept;
    void OnFailure() noexcept;

    // このノードだけの集計
    [[nodiscard]] MemoryStats SelfStats() const noexcept;
    // 子を含めた集計
    [[nodiscard]] MemoryStats Stats() const noexcept;
    // 子を含めたタグごとの集計
    [[nodiscard]] std::array<TagStats, kMemoryTagCount> TagBreakdown() const noexcept;

    // 子を含めて予算を超えているノードを探し、BudgetHandler で知らせる。超えていたノードの数を返す。
    // 1 フレームに 1 回など、定期的に呼ぶ
    std::size_t CheckBudgets() const noexcept;

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

    [[nodiscard]] std::size_t Budget() const noexcept
    {
        return m_budget;
    }

    void SetBudget(std::size_t budget) noexcept
    {
        m_budget = budget;
    }

    // 自分だけの予算。確保のたびに確かめ、超えた瞬間に BudgetHandler を呼ぶ（0 なら予算なし）
    void SetSelfBudget(std::size_t budget) noexcept
    {
        m_selfBudget = budget;
    }

    [[nodiscard]] MemoryNode* Parent() const noexcept
    {
        return m_parent;
    }

    template <class Function>
    void ForEachChild(Function&& function) const
    {
        for (const MemoryNode* child = m_firstChild; child != nullptr; child = child->m_nextSibling)
        {
            function(*child);
        }
    }

private:
    // 確保のたびに書き換えるカウンタ。ほかのメンバと同じキャッシュラインに置かない
    struct alignas(kCacheLineSize) Counters
    {
        std::atomic<std::size_t> currentBytes{0};
        std::atomic<std::size_t> peakBytes{0};
        std::atomic<std::uint64_t> totalAllocations{0};
        std::atomic<std::uint64_t> totalDeallocations{0};
        std::atomic<std::uint64_t> failedAllocations{0};
        std::array<std::atomic<std::size_t>, kMemoryTagCount> tagBytes{};
        std::array<std::atomic<std::uint64_t>, kMemoryTagCount> tagAllocations{};
    };

    // カウンタに value を足す。SingleThread なら、アトミックな加算（lock 付きの命令）を使わない
    template <class T>
    void Add(std::atomic<T>& counter, T value) noexcept
    {
        if (m_threading == NodeThreading::SingleThread)
        {
            counter.store(counter.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
        }
        else
        {
            counter.fetch_add(value, std::memory_order_relaxed);
        }
    }

    void AddTagBreakdown(std::array<TagStats, kMemoryTagCount>& out) const noexcept;
    std::size_t CheckBudgetsRecursive(std::size_t& inclusiveBytes) const noexcept;

    Counters m_counters;
    std::string_view m_name;
    std::size_t m_budget = 0;
    std::size_t m_selfBudget = 0;
    MemoryNode* m_parent = nullptr;
    MemoryNode* m_firstChild = nullptr;
    MemoryNode* m_nextSibling = nullptr;
    NodeThreading m_threading = NodeThreading::MultiThread;
};

// ツリーを、子を含めた使用量・ピーク・予算とともに書き出す
void DumpMemoryTree(const MemoryNode& root, std::FILE* out);

// タグごとの使用量を書き出す（root の子を含めた集計）
void DumpTagBreakdown(const MemoryNode& root, std::FILE* out);

//------------------------------------------------------------------------------
// TrackedAllocator<A>
//   アロケータを包み、確保と解放を MemoryNode に数える。
//   ブロックの直前に 16 バイトのヘッダ（大きさ、タグ）を置いて、解放のときに大きさとタグを知る。
//   GMEM_ENABLE_MEMORY_TRACKING が 0 の構成では、ヘッダも集計もなくなり、そのまま内側に渡す。
//   内側のアロケータがスレッドセーフなら、TrackedAllocator もスレッドセーフ（カウンタはアトミック）。
//   Reset は提供しない。一括解放ではブロックごとの大きさとタグが分からず、集計が狂うからである。
//   リニアやフレームのアロケータは、ブロックごとではなく、アロケータ自身の使用量で監視する。
//------------------------------------------------------------------------------

inline constexpr bool kMemoryTrackingEnabled = GMEM_ENABLE_MEMORY_TRACKING != 0;

template <Allocator A>
class TrackedAllocator
{
public:
    template <class... Args>
    explicit TrackedAllocator(MemoryNode& node, Args&&... args)
        : m_node(&node), m_allocator(std::forward<Args>(args)...)
    {
    }

    TrackedAllocator(const TrackedAllocator&) = delete;
    TrackedAllocator& operator=(const TrackedAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return Allocate(size, alignment, CurrentMemoryTag());
    }

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment, MemoryTag tag) noexcept
    {
        if constexpr (!kMemoryTrackingEnabled)
        {
            return m_allocator.Allocate(size, alignment);
        }
        else
        {
            const std::size_t align = alignment > alignof(Header) ? alignment : alignof(Header);
            const std::size_t prefix = AlignUp(sizeof(Header), align);
            void* base = size <= SIZE_MAX - prefix ? m_allocator.Allocate(prefix + size, align) : nullptr;
            if (base == nullptr)
            {
                m_node->OnFailure();
                return nullptr;
            }
            std::byte* user = static_cast<std::byte*>(base) + prefix;
            ::new (user - sizeof(Header)) Header{size, static_cast<std::uint32_t>(prefix), tag};
            m_node->OnAllocate(size, tag);
            return user;
        }
    }

    void Deallocate(void* ptr) noexcept
    {
        if constexpr (!kMemoryTrackingEnabled)
        {
            m_allocator.Deallocate(ptr);
        }
        else
        {
            if (ptr == nullptr)
            {
                return;
            }
            auto* user = static_cast<std::byte*>(ptr);
            const Header header = *std::launder(reinterpret_cast<const Header*>(user - sizeof(Header)));
            m_node->OnDeallocate(header.size, header.tag);
            m_allocator.Deallocate(user - header.prefix);
        }
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        return m_allocator.Owns(ptr);
    }

    [[nodiscard]] MemoryNode& Node() const noexcept
    {
        return *m_node;
    }

    [[nodiscard]] A& Inner() noexcept
    {
        return m_allocator;
    }

private:
    struct Header
    {
        std::size_t size;
        std::uint32_t prefix; // ブロックの先頭から利用者のメモリまでのバイト数
        MemoryTag tag;
    };
    static_assert(sizeof(Header) == 16);

    MemoryNode* m_node;
    A m_allocator;
};

} // namespace gmem
```


**`Allocators/src/MemoryTracking.cpp`**（新規）

```cpp
#include "gmem/MemoryTracking.h"

#include "gmem/Assert.h"

#include <format>
#include <string>

namespace gmem {

//------------------------------------------------------------------------------
// MemoryTag
//------------------------------------------------------------------------------

namespace {

thread_local MemoryTag t_currentTag = MemoryTag::Untagged;

void DefaultBudgetHandler(const MemoryNode& node, std::size_t currentBytes, std::size_t budget)
{
    std::fprintf(stderr, "予算を超えました：%.*s は %zu バイトを使っています（予算 %zu バイト）\n",
                 static_cast<int>(node.Name().size()), node.Name().data(), currentBytes, budget);
}

std::atomic<BudgetHandler> g_budgetHandler{&DefaultBudgetHandler};

void ReportBudgetExceeded(const MemoryNode& node, std::size_t currentBytes, std::size_t budget)
{
    g_budgetHandler.load(std::memory_order_acquire)(node, currentBytes, budget);
}

// 1234567 → "1.18 MB" のように、読みやすい単位にする
std::string FormatBytes(std::size_t bytes)
{
    constexpr const char* kUnits[] = {"B", "KB", "MB", "GB", "TB"};
    auto value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < std::size(kUnits))
    {
        value /= 1024.0;
        ++unit;
    }
    return unit == 0 ? std::format("{} B", bytes) : std::format("{:.2f} {}", value, kUnits[unit]);
}

void UpdatePeak(std::atomic<std::size_t>& peak, std::size_t value) noexcept
{
    std::size_t current = peak.load(std::memory_order_relaxed);
    while (value > current && !peak.compare_exchange_weak(current, value, std::memory_order_relaxed))
    {
    }
}

} // namespace

MemoryTag CurrentMemoryTag() noexcept
{
    return t_currentTag;
}

ScopedMemoryTag::ScopedMemoryTag(MemoryTag tag) noexcept : m_previous(t_currentTag)
{
    t_currentTag = tag;
}

ScopedMemoryTag::~ScopedMemoryTag()
{
    t_currentTag = m_previous;
}

BudgetHandler SetBudgetHandler(BudgetHandler handler) noexcept
{
    return g_budgetHandler.exchange(handler != nullptr ? handler : &DefaultBudgetHandler, std::memory_order_acq_rel);
}

//------------------------------------------------------------------------------
// MemoryNode
//------------------------------------------------------------------------------

MemoryNode::MemoryNode(std::string_view name, MemoryNode* parent, std::size_t budget,
                       NodeThreading threading) noexcept
    : m_name(name), m_budget(budget), m_parent(parent), m_threading(threading)
{
    if (m_parent != nullptr)
    {
        // 親の子のリストの先頭につなぐ
        m_nextSibling = m_parent->m_firstChild;
        m_parent->m_firstChild = this;
    }
}

MemoryNode::~MemoryNode()
{
    GMEM_ASSERT(m_firstChild == nullptr, "子のノードより先に親のノードを壊しています");
    if (m_parent == nullptr)
    {
        return;
    }
    // 親の子のリストから外す
    for (MemoryNode** link = &m_parent->m_firstChild; *link != nullptr; link = &(*link)->m_nextSibling)
    {
        if (*link == this)
        {
            *link = m_nextSibling;
            break;
        }
    }
}

void MemoryNode::OnAllocate(std::size_t bytes, MemoryTag tag) noexcept
{
    const auto tagIndex = static_cast<std::size_t>(tag);
    GMEM_ASSERT(tagIndex < kMemoryTagCount, "タグの値が範囲外です");

    std::size_t previous = 0;
    if (m_threading == NodeThreading::SingleThread)
    {
        previous = m_counters.currentBytes.load(std::memory_order_relaxed);
        m_counters.currentBytes.store(previous + bytes, std::memory_order_relaxed);
    }
    else
    {
        previous = m_counters.currentBytes.fetch_add(bytes, std::memory_order_relaxed);
    }
    const std::size_t current = previous + bytes;
    UpdatePeak(m_counters.peakBytes, current); // ほとんどの場合、読むだけで終わる
    Add(m_counters.totalAllocations, std::uint64_t{1});
    Add(m_counters.tagBytes[tagIndex], bytes);
    Add(m_counters.tagAllocations[tagIndex], std::uint64_t{1});

    // 自分だけの予算は、超えた瞬間（境目をまたいだ確保）にだけ知らせる
    if (m_selfBudget != 0 && previous <= m_selfBudget && current > m_selfBudget) [[unlikely]]
    {
        ReportBudgetExceeded(*this, current, m_selfBudget);
    }
}

void MemoryNode::OnDeallocate(std::size_t bytes, MemoryTag tag) noexcept
{
    const auto tagIndex = static_cast<std::size_t>(tag);
    GMEM_ASSERT(tagIndex < kMemoryTagCount, "タグの値が範囲外です");
    // 符号なしの加算は 2^N を法とするので、0 - bytes を足すと bytes を引いたことになる
    Add(m_counters.currentBytes, std::size_t{0} - bytes);
    Add(m_counters.totalDeallocations, std::uint64_t{1});
    Add(m_counters.tagBytes[tagIndex], std::size_t{0} - bytes);
}

void MemoryNode::OnFailure() noexcept
{
    Add(m_counters.failedAllocations, std::uint64_t{1});
}

MemoryStats MemoryNode::SelfStats() const noexcept
{
    // カウンタは別々に読むので、ほかのスレッドが確保している最中なら、少しずれることがある（目安としては十分）
    MemoryStats stats;
    stats.currentBytes = m_counters.currentBytes.load(std::memory_order_relaxed);
    stats.peakBytes = m_counters.peakBytes.load(std::memory_order_relaxed);
    stats.totalAllocations = m_counters.totalAllocations.load(std::memory_order_relaxed);
    stats.totalDeallocations = m_counters.totalDeallocations.load(std::memory_order_relaxed);
    // 生きているブロックの数は、確保と解放の回数の差から求める（カウンタを 1 つ減らせる）
    stats.currentAllocations = static_cast<std::size_t>(stats.totalAllocations - stats.totalDeallocations);
    stats.failedAllocations = m_counters.failedAllocations.load(std::memory_order_relaxed);
    return stats;
}

MemoryStats MemoryNode::Stats() const noexcept
{
    MemoryStats stats = SelfStats();
    ForEachChild([&stats](const MemoryNode& child) { stats += child.Stats(); });
    return stats;
}

void MemoryNode::AddTagBreakdown(std::array<TagStats, kMemoryTagCount>& out) const noexcept
{
    for (std::size_t i = 0; i < kMemoryTagCount; ++i)
    {
        out[i].currentBytes += m_counters.tagBytes[i].load(std::memory_order_relaxed);
        out[i].totalAllocations += m_counters.tagAllocations[i].load(std::memory_order_relaxed);
    }
    ForEachChild([&out](const MemoryNode& child) { child.AddTagBreakdown(out); });
}

std::array<TagStats, kMemoryTagCount> MemoryNode::TagBreakdown() const noexcept
{
    std::array<TagStats, kMemoryTagCount> result{};
    AddTagBreakdown(result);
    return result;
}

std::size_t MemoryNode::CheckBudgetsRecursive(std::size_t& inclusiveBytes) const noexcept
{
    std::size_t exceeded = 0;
    inclusiveBytes = m_counters.currentBytes.load(std::memory_order_relaxed);
    ForEachChild([&](const MemoryNode& child) {
        std::size_t childBytes = 0;
        exceeded += child.CheckBudgetsRecursive(childBytes);
        inclusiveBytes += childBytes;
    });
    if (m_budget != 0 && inclusiveBytes > m_budget)
    {
        ReportBudgetExceeded(*this, inclusiveBytes, m_budget);
        ++exceeded;
    }
    return exceeded;
}

std::size_t MemoryNode::CheckBudgets() const noexcept
{
    std::size_t inclusiveBytes = 0;
    return CheckBudgetsRecursive(inclusiveBytes);
}

//------------------------------------------------------------------------------
// 書き出し
//------------------------------------------------------------------------------

namespace {

void DumpNode(const MemoryNode& node, int depth, std::FILE* out)
{
    const MemoryStats stats = node.Stats();
    const std::string name = std::string(static_cast<std::size_t>(depth) * 2, ' ') + std::string(node.Name());
    std::string budget = "-";
    std::string usage = "-";
    if (node.Budget() != 0)
    {
        budget = FormatBytes(node.Budget());
        const double percent = 100.0 * static_cast<double>(stats.currentBytes) / static_cast<double>(node.Budget());
        usage = std::format("{:.1f}%{}", percent, stats.currentBytes > node.Budget() ? " !!" : "");
    }
    const std::string line = std::format("{:<28}{:>12}{:>12}{:>12}{:>10}{:>10}{:>12}\n", name,
                                         FormatBytes(stats.currentBytes), FormatBytes(stats.peakBytes), budget,
                                         usage, stats.currentAllocations, stats.totalAllocations);
    std::fputs(line.c_str(), out);
    node.ForEachChild([depth, out](const MemoryNode& child) { DumpNode(child, depth + 1, out); });
}

} // namespace

void DumpMemoryTree(const MemoryNode& root, std::FILE* out)
{
    const std::string header =
        std::format("{:<28}{:>12}{:>12}{:>12}{:>10}{:>10}{:>12}\n", "Node", "Current", "Peak*", "Budget", "Use", "Live",
                    "Allocs");
    std::fputs(header.c_str(), out);
    DumpNode(root, 0, out);
    std::fputs("* 子を含むノードのピークは、子のピークの合計（同時に最大になったとは限らない）\n", out);
}

void DumpTagBreakdown(const MemoryNode& root, std::FILE* out)
{
    const auto tags = root.TagBreakdown();
    std::fputs(std::format("{:<12}{:>12}{:>12}\n", "Tag", "Current", "Allocs").c_str(), out);
    for (std::size_t i = 0; i < kMemoryTagCount; ++i)
    {
        if (tags[i].totalAllocations == 0)
        {
            continue;
        }
        const std::string line = std::format("{:<12}{:>12}{:>12}\n", MemoryTagName(static_cast<MemoryTag>(i)),
                                             FormatBytes(tags[i].currentBytes), tags[i].totalAllocations);
        std::fputs(line.c_str(), out);
    }
}

} // namespace gmem
```


集計の単位を `MemoryNode` というクラスにしました。アロケータそのものではなく、別のオブジェクトにしたのには理由があります。

- 複数のアロケータを 1 つのノードに数えたいことがある（描画のフレームアロケータと描画のヒープを、まとめて「Rendering」と数える）
- アロケータの種類によって数え方が違う（リニアアロケータは個別の解放がない）
- 27.3節のツリーを作るのに、アロケータの型をそろえる必要がなくなる

### `TrackedAllocator<A>`：数えるラッパ

`TrackedAllocator<A>` は、確保と解放をノードに数えるラッパです。解放のときに「何バイトのブロックだったか」を知る必要があるので、ブロックの直前に 16 バイトのヘッダを置き、大きさとタグを記録します。

ヘッダを置かずに済む方法もあります。[第15章](chapter15.md)のサイズクラスアロケータのように、ポインタから大きさを求められる（`UsableSize`）アロケータなら、その値を数えればよいのです。ただし、その場合は「利用者が求めた大きさ」ではなく「切り上げた大きさ」を数えることになり、タグも記録できません。本書では、どのアロケータにも使えるヘッダ方式を選びました。

リニアアロケータやフレームアロケータのように `Reset` でまとめて解放するアロケータは、`TrackedAllocator` で包みません。ブロックごとの大きさを知らずに解放されるので、集計が合わなくなるからです。これらは、アロケータ自身の使用量（`Used()`、`PeakUsed()`）を見ます。

### カウンタのコスト

カウンタは、どのスレッドからでも更新できるように `std::atomic` にしています。実際に測ってみると、思った以上に高くつきました。Profile のビルドで、1 回の確保と解放の組の時間です。

| 構成 | 時間 |
|---|---|
| TLSF のみ | 14.2 ns |
| `TrackedAllocator<TLSF>`（最初の実装） | 47.7 ns |

カウンタの更新だけで 33ns かかっています。最初の実装は、確保で 5 回、解放で 4 回の `fetch_add` を行っていました。`fetch_add` は x64 では `lock xadd` 命令になり、競合がなくても 1 回 4〜5ns かかります。キャッシュラインを排他的に確保し、それまでの書き込みをすべてメモリに反映させる（ストアバッファを空にする）必要があるからです。

そこで、2 つの改善をしました。

1. **生きているブロックの数を数えない**。確保の回数 − 解放の回数で求められるので、カウンタを 1 つ減らせる
2. **1 つのスレッドだけが更新するノードは、アトミックな加算を使わない**。`NodeThreading::SingleThread` を指定すると、`load` と `store` に分けた更新をします。`relaxed` の `load` と `store` は、x64 では普通の `mov` 命令になります。ほかのスレッドから読んでも値が壊れることはなく（アトミックな読み書きなので）、少し古い値が見えるだけです

| 構成（Profile） | 時間 | TLSF との差 |
|---|---|---|
| TLSF のみ | 14.2 ns | ― |
| `TrackedAllocator`、`MultiThread` | 40.3 ns | +26 ns |
| `TrackedAllocator`、`SingleThread` | 20.1 ns | +6 ns |

ゲームのアロケータの多くは、1 つのスレッドから使います（スレッドごとのヒープ、メインスレッドのヒープ）。それらには `SingleThread` を指定すれば、計測のコストは 6ns まで下がります。

### 共有するカウンタは、スレッドが増えると遅くなる

複数のスレッドが**同じノード**を更新すると、どうなるでしょうか。カウンタの更新だけを、スレッドの数を変えて測りました（Profile）。

| スレッド数 | 同じノードを更新 | スレッドごとに別のノード |
|---|---|---|
| 1 | 26.7 ns | 26.7 ns |
| 2 | 151 ns | 27.2 ns |
| 4 | 316 ns | 27.4 ns |
| 8 | 614 ns | 27.5 ns |

同じノードを 8 スレッドで更新すると、1 回の確保と解放の組あたり 614ns、23 倍遅くなります。[第17章](chapter17.md)で見た、キャッシュラインの奪い合い（フォールスシェアリングと同じ現象）です。スレッドごとに別のノードにすれば、スレッドが増えても速さは変わりません。

`MemoryNode` が、確保のたびに親のノードを更新せず、**読むときに子を足す**設計にしたのは、このためです。すべての確保で根のノードを更新すると、すべてのスレッドが根のカウンタを奪い合います。カウンタを `alignas(kCacheLineSize)` の `Counters` 構造体にまとめているのも、ノードの名前やツリーのポインタ（読むだけのデータ）と、同じキャッシュラインに置かないためです。

> **実務の話**　スレッドごとのヒープ（[第21章](chapter21.md)のスレッドキャッシュなど）を計測するときは、ノードもスレッドごとに作り、`SingleThread` にします。「Rendering」の合計を見たいときは、スレッドごとのノードを「Rendering」の子にします。

### `Profile` のビルドで計測する

`GMEM_ENABLE_MEMORY_TRACKING` は、Debug と Profile で有効、Release で無効です。

**`Allocators/include/gmem/Config.h`**（変更）

```diff
@@ -56,12 +56,17 @@
 
 // デバッグ用のアロケータ（第26章の MaybeDebugAllocator）：Debug だけで有効
 #if !defined(GMEM_ENABLE_DEBUG_ALLOCATOR)
 #define GMEM_ENABLE_DEBUG_ALLOCATOR GMEM_CONFIG_DEBUG
 #endif
 
+// メモリトラッキング（第27章の TrackedAllocator）：Debug と Profile で有効
+#if !defined(GMEM_ENABLE_MEMORY_TRACKING)
+#define GMEM_ENABLE_MEMORY_TRACKING (GMEM_CONFIG_DEBUG || GMEM_CONFIG_PROFILE)
+#endif
+
 //------------------------------------------------------------------------------
 // コンパイラ固有の機能
 //------------------------------------------------------------------------------
 
 #define GMEM_FORCEINLINE __forceinline
 #define GMEM_NOINLINE __declspec(noinline)
```


Release では、`TrackedAllocator` は内側のアロケータにそのまま渡すだけになり、ヘッダも集計もなくなります（`if constexpr` で分岐を消しています）。Release で測ると、TLSF のみが 12.9ns、`TrackedAllocator<TLSF>` が 13.6ns で、差は誤差の範囲です。

メモリの計測は Profile のビルドで行うのが基本です。Debug のビルドは、最適化がないうえ、前章の埋め尽くしやガードバイトが入るので、メモリの使い方が本番とずれます。

## 27.2 メモリタグによるカテゴリ別集計

ノードは「どのアロケータから確保したか」で分類します。しかし、知りたいのは「何のために確保したか」であることも多いのです。汎用ヒープの 300MB のうち、AI がいくら、アニメーションがいくらを使っているのか。そこで、確保に**タグ**を付けます。

**`Allocators/include/gmem/MemoryTag.h`**（新規）

```cpp
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace gmem {

//------------------------------------------------------------------------------
// MemoryTag
//   確保したメモリを「何に使ったか」で分類するためのタグ。
//   アロケータ（どこから確保したか）とは別の軸で集計する。
//   たとえば、同じ汎用ヒープから確保したメモリでも、描画のためか、AI のためかを区別できる。
//------------------------------------------------------------------------------

enum class MemoryTag : std::uint8_t
{
    Untagged,  // タグを付けずに確保したもの
    Core,      // エンジンの基盤（コンテナ、文字列、ファイル）
    Rendering, // 描画（メッシュ、テクスチャの管理情報、描画コマンド）
    Physics,
    Audio,
    Animation,
    AI,
    UI,
    Gameplay, // ゲームのロジック（エンティティ、コンポーネント）
    Streaming, // アセットの読み込み
    Count,
};

inline constexpr std::size_t kMemoryTagCount = static_cast<std::size_t>(MemoryTag::Count);

[[nodiscard]] constexpr std::string_view MemoryTagName(MemoryTag tag) noexcept
{
    constexpr std::string_view kNames[] = {
        "Untagged", "Core", "Rendering", "Physics", "Audio", "Animation", "AI", "UI", "Gameplay", "Streaming",
    };
    static_assert(std::size(kNames) == kMemoryTagCount, "タグの名前の数が合っていません");
    const auto index = static_cast<std::size_t>(tag);
    return index < kMemoryTagCount ? kNames[index] : "?";
}

// このスレッドの「今のタグ」。確保のときにタグを指定しなければ、これが使われる
[[nodiscard]] MemoryTag CurrentMemoryTag() noexcept;

//------------------------------------------------------------------------------
// ScopedMemoryTag
//   生きている間だけ、このスレッドの今のタグを切り替える（入れ子にできる）。
//
//   {
//       gmem::ScopedMemoryTag tag(gmem::MemoryTag::AI);
//       navMesh = BuildNavMesh(); // この中の確保はすべて AI に数えられる
//   }
//------------------------------------------------------------------------------

class ScopedMemoryTag
{
public:
    explicit ScopedMemoryTag(MemoryTag tag) noexcept;
    ~ScopedMemoryTag();

    ScopedMemoryTag(const ScopedMemoryTag&) = delete;
    ScopedMemoryTag& operator=(const ScopedMemoryTag&) = delete;

private:
    MemoryTag m_previous;
};

} // namespace gmem
```


タグの付け方は 2 通りあります。

```cpp
// 1. 確保のときに明示する
void* p = heap.Allocate(size, alignment, gmem::MemoryTag::Audio);

// 2. スコープで、このスレッドの「今のタグ」を切り替える
{
    gmem::ScopedMemoryTag tag(gmem::MemoryTag::AI);
    navMesh = BuildNavMesh(); // この中の確保は、すべて AI に数えられる
}
```

2 の方法が便利なのは、**呼び出し先のコードを変えずにタグを付けられる**ところです。`BuildNavMesh` の中で `std::vector` が確保しても、第24章のアダプタを通して `TrackedAllocator` に届けば、AI に数えられます。サブシステムの更新関数（`AISystem::Update` など）の入り口に 1 行書くだけで、そのサブシステムの確保が分類されます。

今のタグは `thread_local` 変数に置いています。ジョブシステムのワーカーで動くジョブでは、ジョブを投げたスレッドのタグは引き継がれません。必要なら、ジョブの中で改めて `ScopedMemoryTag` を置きます。

タグはヘッダに記録するので、**解放は、確保したときのタグから引かれます**。AI が確保したメモリを UI のコードが解放しても、AI の使用量が減ります。テストの `BreaksDownByTag` で確かめています。

> **実務の話**　タグの数は、少なすぎても多すぎても役に立ちません。本書の 10 個程度が、チームの「予算の会議」で話す単位と合うことが多いです。もっと細かく見たいときは、タグを増やすのではなく、ノードのツリーを深くします。

## 27.3 アロケータ階層ツリーと予算超過の検出

### ツリーを作る

ノードは親子でつながり、ツリーを作ります。

```cpp
gmem::MemoryNode root("Root");
gmem::MemoryNode rendering("Rendering", &root, 512_MiB);     // 子を含めた予算
gmem::MemoryNode meshes("Meshes", &rendering, 256_MiB);
gmem::MemoryNode textures("Textures", &rendering, 256_MiB);
gmem::MemoryNode gameplay("Gameplay", &root, 128_MiB);

gmem::TrackedAllocator<gmem::TlsfAllocator> meshHeap(meshes, *meshRegion);
```

`DumpMemoryTree` で書き出すと、次のようになります。

```text
Node                             Current       Peak*      Budget       Use      Live      Allocs
Root                           512.00 KB   512.00 KB           -         -         1           1
  Rendering                    512.00 KB   512.00 KB     1.00 MB     50.0%         1           1
* 子を含むノードのピークは、子のピークの合計（同時に最大になったとは限らない）
```

子を含むノードのピークには注意が必要です。子のカウンタは別々に更新されるので、「子を含めた合計の最大値」は記録していません。表示しているのは子のピークの合計で、本当のピークの上限です。メッシュのピークがロードの最中、テクスチャのピークがプレイの最中なら、同時に最大になることはありません。正確な合計のピークが必要なら、27.5節のように、フレームごとに合計を記録して最大値をとります。

### 2 種類の予算

予算の検出は、2 か所で行います。

| 予算 | 設定 | 確かめるとき | 用途 |
|---|---|---|---|
| 自分だけの予算 | `SetSelfBudget` | 確保のたび（超えた瞬間） | 1 つのアロケータの暴走を、その場で捕まえる |
| 子を含めた予算 | コンストラクタ、`SetBudget` | `CheckBudgets` を呼んだとき | サブシステム全体の予算の管理 |

自分だけの予算は、確保のたびに確かめても安く済みます。自分のカウンタの更新で得た値と比べるだけだからです。**超えた瞬間だけ**知らせるので、超えたまま確保を続けても、知らせは 1 回です。ブレークポイントを置けば、予算を超えさせた確保のコールスタックが分かります。

子を含めた予算は、子のカウンタを足さないと分かりません。確保のたびに足すと遅いので、`CheckBudgets` を 1 フレームに 1 回呼んで確かめます。テストの `CheckBudgetsFindsParentOverBudget` のように、メッシュとテクスチャがどちらも予算内でも、合わせて Rendering の予算を超えていれば検出できます。

予算を超えたときの動作は `SetBudgetHandler` で差し替えられます。標準では標準エラー出力に書くだけです。実際のゲームでは、画面の隅に赤い警告を出し、QA のバグ報告に添付されるログに残します。

> **実務の話**　予算の超過で**ゲームを止めてはいけません**。開発中のゲームは、ほぼ常に、どこかが予算を超えています。止めるとほかの人の作業が進まなくなります。目立つ警告を出し、毎日の自動テストで超過の一覧を集計して、担当者に知らせるのが現実的です。

## 27.4 メモリマップのダンプと可視化

断片化率という 1 つの数字だけでは、ヒープの中で何が起きているかは分かりません。ヒープの中のブロックの並びを、そのまま絵にします。

### ブロックをたどる

第12章の `FreeListAllocator` と第13章の `TlsfAllocator` は、境界タグのおかげで、先頭から順にすべてのブロックをたどれます。そのための関数 `VisitBlocks` を足します。

**`Allocators/include/gmem/FreeListAllocator.h`**（変更）

```diff
@@ -36,12 +36,16 @@ struct FreeListStats
     {
         return freeBytes == 0 ? 0.0
                               : 1.0 - static_cast<double>(largestFreeBlock) / static_cast<double>(freeBytes);
     }
 };
 
+// ブロックを1つずつ知らせる関数（VisitBlocks で使う。第27章のメモリマップ用）。
+// offset は管理している領域の先頭からのバイト数、size はヘッダなどを含むブロック全体の大きさ
+using BlockVisitor = void (*)(void* context, std::size_t offset, std::size_t size, bool used);
+
 //------------------------------------------------------------------------------
 // FreeListAllocator
 //   大きさのばらばらなブロックを、任意の順番で確保・解放できる汎用のアロケータ。
 //   - 確保：空きブロックのリストから十分な大きさのブロックを探し、余りを切り分ける。O(空きブロックの数)
 //   - 解放：隣の空きブロックと結合してから、リストに戻す。O(1)
 //   - 断片化：起きる。隣どうしの空きを結合して和らげる
@@ -91,12 +95,15 @@ public:
     // 状態を集計する。空きブロックの数に比例する時間がかかる
     [[nodiscard]] FreeListStats GetStats() const noexcept;
 
     // 内部の構造が正しいかを、すべてのブロックをたどって確かめる（テストとデバッグ用）
     [[nodiscard]] bool Validate() const noexcept;
 
+    // 先頭から順に、すべてのブロックについて visitor を呼ぶ。ブロックの数に比例する時間がかかる
+    void VisitBlocks(BlockVisitor visitor, void* context) const noexcept;
+
     // これまでの確保で、空きブロックを何個調べたかの合計（探し方の比較に使う）
     [[nodiscard]] std::uint64_t SearchSteps() const noexcept
     {
         return m_searchSteps;
     }
 
```


**`Allocators/src/FreeListAllocator.cpp`**（変更）

```diff
@@ -317,12 +317,22 @@ FreeListStats FreeListAllocator::GetStats() const noexcept
         const std::size_t size = HeaderAt(BlockOf(node))->size;
         stats.largestFreeBlock = std::max(stats.largestFreeBlock, size);
     }
     return stats;
 }
 
+void FreeListAllocator::VisitBlocks(BlockVisitor visitor, void* context) const noexcept
+{
+    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
+    {
+        const BlockHeader* header = HeaderAt(block);
+        visitor(context, static_cast<std::size_t>(block - m_begin), header->size, header->tag == kUsedTag);
+        block += header->size;
+    }
+}
+
 bool FreeListAllocator::Validate() const noexcept
 {
     // 1. 先頭から順にすべてのブロックをたどる
     std::size_t freeBlocks = 0;
     std::size_t freeBytes = 0;
     std::size_t usedBlocks = 0;
```


**`Allocators/include/gmem/TlsfAllocator.h`**（変更）

```diff
@@ -93,12 +93,15 @@ public:
         return m_capacity;
     }
 
     // 状態の集計（FreeListAllocator と同じ形式）。空きブロックの数に比例する時間がかかる
     [[nodiscard]] FreeListStats GetStats() const noexcept;
 
+    // 先頭から順に、すべてのブロックについて visitor を呼ぶ。ブロックの数に比例する時間がかかる
+    void VisitBlocks(BlockVisitor visitor, void* context) const noexcept;
+
     // 内部の構造（ブロックの並び、リスト、ビットマップ）が正しいかを確かめる（テスト用）
     [[nodiscard]] bool Validate() const noexcept;
 
 private:
     using FreeNode = detail::FreeListNode;
 
```


**`Allocators/src/TlsfAllocator.cpp`**（変更）

```diff
@@ -297,12 +297,22 @@ FreeListStats TlsfAllocator::GetStats() const noexcept
             }
         }
     }
     return stats;
 }
 
+void TlsfAllocator::VisitBlocks(BlockVisitor visitor, void* context) const noexcept
+{
+    for (std::byte* block = m_begin; block < m_begin + m_capacity;)
+    {
+        const BlockHeader* header = HeaderAt(block);
+        visitor(context, static_cast<std::size_t>(block - m_begin), header->size, header->tag == kUsedTag);
+        block += header->size;
+    }
+}
+
 bool TlsfAllocator::Validate() const noexcept
 {
     // 1. 先頭から順にすべてのブロックをたどる
     std::size_t freeBlocks = 0;
     std::size_t freeBytes = 0;
     std::size_t usedBlocks = 0;
```


`VisitBlocks` は、テンプレートではなく関数ポインタと `void*` の組で、ブロックを知らせます。実装を `.cpp` に置いたまま、ブロックの形式（`BoundaryTagBlock.h`）を公開ヘッダに出さずに済むからです。

### メモリマップ

**`Allocators/include/gmem/MemoryMap.h`**（新規）

```cpp
#pragma once

#include "gmem/FreeListAllocator.h"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace gmem {

// ブロックをたどれるヒープ（FreeListAllocator、TlsfAllocator）
template <class Heap>
concept BlockVisitableHeap = requires(const Heap& heap, BlockVisitor visitor, void* context) {
    { heap.VisitBlocks(visitor, context) } noexcept;
    { heap.Capacity() } noexcept -> std::convertible_to<std::size_t>;
};

struct MemoryMapBlock
{
    std::size_t offset;
    std::size_t size;
    bool used;
};

//------------------------------------------------------------------------------
// MemoryMap
//   ヒープの、ある時点のブロックの並びを写し取ったもの（メモリマップ）。
//   文字や画像にして、断片化の様子を目で見られるようにする。
//   開発用の道具なので、写し取ったブロックの記録には std::vector（グローバルな new）を使う。
//   ゲームのループの外（ポーズ中や、デバッグ用のコマンド）で使うこと。
//------------------------------------------------------------------------------

class MemoryMap
{
public:
    template <BlockVisitableHeap Heap>
    [[nodiscard]] static MemoryMap Capture(const Heap& heap)
    {
        MemoryMap map;
        map.m_capacity = heap.Capacity();
        heap.VisitBlocks(
            [](void* context, std::size_t offset, std::size_t size, bool used) {
                static_cast<MemoryMap*>(context)->m_blocks.push_back({offset, size, used});
            },
            &map);
        return map;
    }

    [[nodiscard]] std::span<const MemoryMapBlock> Blocks() const noexcept
    {
        return m_blocks;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    [[nodiscard]] std::size_t UsedBytes() const noexcept;
    [[nodiscard]] std::size_t FreeBytes() const noexcept;
    [[nodiscard]] std::size_t FreeBlockCount() const noexcept;
    [[nodiscard]] std::size_t LargestFreeBlock() const noexcept;

    // 外部断片化の度合い（FreeListStats::Fragmentation と同じ定義）
    [[nodiscard]] double Fragmentation() const noexcept;

    // 領域を cells 個に等分し、それぞれのうち使用中のブロックが占める割合（0〜1）を返す
    [[nodiscard]] std::vector<float> Occupancy(std::size_t cells) const;

    // 1 文字を 1 区画にした、columns × rows の文字の地図。
    //   '#' 全部使用中、'+' 半分以上、':' 半分未満、'.' 全部空き
    [[nodiscard]] std::string RenderText(std::size_t columns, std::size_t rows) const;

    // 1 ピクセルを 1 区画にした画像を、24 ビットの BMP ファイルに書く（Windows の標準のビューアで見られる）
    bool WriteBmp(const char* path, std::size_t width, std::size_t height) const;

    // 空きブロックの大きさの分布。要素 i は、大きさが [2^i, 2^(i+1)) の空きブロックの数
    [[nodiscard]] std::array<std::size_t, 64> FreeSizeHistogram() const noexcept;

private:
    std::vector<MemoryMapBlock> m_blocks;
    std::size_t m_capacity = 0;
};

} // namespace gmem
```


**`Allocators/src/MemoryMap.cpp`**（新規）

```cpp
#include "gmem/MemoryMap.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>

namespace gmem {

std::size_t MemoryMap::UsedBytes() const noexcept
{
    std::size_t bytes = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        bytes += block.used ? block.size : 0;
    }
    return bytes;
}

std::size_t MemoryMap::FreeBytes() const noexcept
{
    std::size_t bytes = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        bytes += block.used ? 0 : block.size;
    }
    return bytes;
}

std::size_t MemoryMap::FreeBlockCount() const noexcept
{
    return static_cast<std::size_t>(std::ranges::count(m_blocks, false, &MemoryMapBlock::used));
}

std::size_t MemoryMap::LargestFreeBlock() const noexcept
{
    std::size_t largest = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used)
        {
            largest = std::max(largest, block.size);
        }
    }
    return largest;
}

double MemoryMap::Fragmentation() const noexcept
{
    const std::size_t freeBytes = FreeBytes();
    return freeBytes == 0 ? 0.0 : 1.0 - static_cast<double>(LargestFreeBlock()) / static_cast<double>(freeBytes);
}

std::vector<float> MemoryMap::Occupancy(std::size_t cells) const
{
    std::vector<double> usedBytes(cells, 0.0);
    if (cells == 0 || m_capacity == 0)
    {
        return {};
    }
    const double cellSize = static_cast<double>(m_capacity) / static_cast<double>(cells);

    // 使用中のブロックが重なる区画に、重なったバイト数を足す
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used)
        {
            continue;
        }
        const double begin = static_cast<double>(block.offset);
        const double end = static_cast<double>(block.offset + block.size);
        auto first = static_cast<std::size_t>(begin / cellSize);
        auto last = std::min(static_cast<std::size_t>(end / cellSize), cells - 1);
        for (std::size_t cell = first; cell <= last; ++cell)
        {
            const double cellBegin = static_cast<double>(cell) * cellSize;
            const double overlap = std::min(end, cellBegin + cellSize) - std::max(begin, cellBegin);
            usedBytes[cell] += std::max(overlap, 0.0);
        }
    }

    std::vector<float> occupancy(cells);
    for (std::size_t cell = 0; cell < cells; ++cell)
    {
        occupancy[cell] = static_cast<float>(std::min(usedBytes[cell] / cellSize, 1.0));
    }
    return occupancy;
}

std::string MemoryMap::RenderText(std::size_t columns, std::size_t rows) const
{
    const std::vector<float> occupancy = Occupancy(columns * rows);
    std::string text;
    text.reserve((columns + 1) * rows);
    for (std::size_t row = 0; row < rows; ++row)
    {
        for (std::size_t column = 0; column < columns; ++column)
        {
            const float value = occupancy[row * columns + column];
            // 少しでも使われていれば '.' にしない（小さなブロックを見落とさない）
            text += value >= 0.999f ? '#' : value >= 0.5f ? '+' : value > 0.0f ? ':' : '.';
        }
        text += '\n';
    }
    return text;
}

bool MemoryMap::WriteBmp(const char* path, std::size_t width, std::size_t height) const
{
    const std::vector<float> occupancy = Occupancy(width * height);
    const std::size_t rowBytes = (width * 3 + 3) & ~std::size_t{3}; // 各行は 4 バイトの倍数にそろえる
    const std::size_t imageBytes = rowBytes * height;

    std::FILE* file = nullptr;
    if (fopen_s(&file, path, "wb") != 0 || file == nullptr)
    {
        return false;
    }

    auto put16 = [file](std::uint16_t v) { std::fwrite(&v, sizeof(v), 1, file); };
    auto put32 = [file](std::uint32_t v) { std::fwrite(&v, sizeof(v), 1, file); };

    // BITMAPFILEHEADER（14 バイト）と BITMAPINFOHEADER（40 バイト）
    put16(0x4D42); // "BM"
    put32(static_cast<std::uint32_t>(54 + imageBytes));
    put32(0);
    put32(54);
    put32(40);
    put32(static_cast<std::uint32_t>(width));
    put32(static_cast<std::uint32_t>(-static_cast<std::int32_t>(height))); // 負の高さ：上の行から順に並べる
    put16(1);
    put16(24);
    put32(0); // 圧縮なし
    put32(static_cast<std::uint32_t>(imageBytes));
    put32(2835); // 72 DPI
    put32(2835);
    put32(0);
    put32(0);

    // 空きは暗い青、使用中は橙。使用率で色を混ぜる
    std::vector<std::uint8_t> row(rowBytes, 0);
    for (std::size_t y = 0; y < height; ++y)
    {
        for (std::size_t x = 0; x < width; ++x)
        {
            const float t = occupancy[y * width + x];
            auto mix = [t](float freeValue, float usedValue) {
                return static_cast<std::uint8_t>(freeValue + (usedValue - freeValue) * t);
            };
            row[x * 3 + 0] = mix(80.0f, 40.0f);   // B
            row[x * 3 + 1] = mix(40.0f, 140.0f);  // G
            row[x * 3 + 2] = mix(30.0f, 240.0f);  // R
        }
        std::fwrite(row.data(), 1, rowBytes, file);
    }
    std::fclose(file);
    return true;
}

std::array<std::size_t, 64> MemoryMap::FreeSizeHistogram() const noexcept
{
    std::array<std::size_t, 64> histogram{};
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used && block.size != 0)
        {
            ++histogram[static_cast<std::size_t>(std::bit_width(block.size) - 1)];
        }
    }
    return histogram;
}

} // namespace gmem
```


`MemoryMap::Capture` で、ある時点のブロックの並びを写し取ります。写し取った後は、ヒープを触らずに、ゆっくり絵にできます。

- `RenderText`：1 文字を 1 区画とした文字の地図。コンソールやログに出せる
- `WriteBmp`：1 ピクセルを 1 区画とした画像。使用中を橙、空きを暗い青で塗る
- `FreeSizeHistogram`：空きブロックの大きさの分布。「16KB の確保ができない」原因を調べるのに使う

### 断片化を目で見る

[第13章](chapter13.md)のゲームを模した確保の列を、半分まで流したところで、TLSF と First-Fit のメモリマップを写し取りました（16MB の領域。テストの `GameLikeTraceSnapshot` を、環境変数 `GMEM_DUMP_MEMORY_MAP=1` を付けて実行）。

```text
TLSF: used 3038 KB, free 13345 KB in 217 blocks, largest free 12939 KB, fragmentation 0.030
++++++++++++++++++#+++++:+++++++++++++#++++##++++++#+++:+::+++##
++#++:++++#++#+##+##++#:+.++++###+:###+#++#####+.+###+######+.+#
#++###++################+..:#####:..............................
................................................................
（以下、空き）

FirstFit: used 3028 KB, free 13355 KB in 1852 blocks, largest free 10482 KB, fragmentation 0.215
::::+:::+:++::::::::::++::::+:::::+:::::::::::+++:::+++::::::+::
+:::::+:::::::::::::::+::.:+:+::+#+:++::++::.:::::::::+.::::++:+
+:.:::.::::##++:++:::.::.::::.:::::#+::##+::::++#+##+:.:#+:.:+##
:::#:.:++::::#+#+##+:++::+#+#+:##+##+..+#:+#+##:.+#####:.+#+##+#
######+..:##########+...........................................
（以下、空き）
```

| | TLSF | First-Fit |
|---|---|---|
| 使用中 | 3,038 KB | 3,028 KB |
| 空きブロックの数 | 217 | 1,852 |
| 最大の空きブロック | 12,939 KB | 10,482 KB |
| 断片化率 | 0.030 | 0.215 |
| ブロックが散らばった範囲 | 先頭の約 2.6 行分 | 先頭の約 4.3 行分 |

画像にすると、違いがよく分かります（512 × 256 ピクセル。1 ピクセルが 128 バイト）。

TLSF：

![TLSF のメモリマップ](images/ch27_memory_map_tlsf.png)

First-Fit：

![First-Fit のメモリマップ](images/ch27_memory_map_firstfit.png)

使っているメモリは同じ約 3MB なのに、First-Fit は、ブロックが TLSF の 1.6 倍の範囲に散らばり、`:`（半分未満しか使われていない区画）が目立ちます。First-Fit は先頭から最初に入る穴を使うので、大きな穴に小さなブロックを入れて穴を細切れにし、次の大きなブロックは後ろへ追いやられるからです。TLSF は大きさの近い空きブロックを選ぶ（Good-Fit）ので、穴の大きさに合ったブロックが入り、空きは後ろの大きな 1 つにまとまります。

数字で見た断片化率（0.03 と 0.215）よりも、絵のほうが「どこに」「どう」散らばっているかを伝えます。ゲームのデバッグ用のメニューに「ヒープのメモリマップを保存」という項目を置いておくと、断片化の相談を受けたときに、まず絵を見せてもらえます。

> **実務の話**　メモリマップは、1 枚よりも**時系列**で見るほうが役に立ちます。レベルを 10 回ロードしてアンロードし、毎回の終わりにメモリマップを保存して並べると、少しずつ散らばっていく様子（または、レベルのデータが消えた跡に残る小さなブロック＝リークや長寿命のブロック）が一目で分かります。

## 27.5 フレームごとの確保回数を監視する

ゲームが安定して動いている場面（同じ場所に立っているだけ、など）では、汎用ヒープからの確保は、フレームごとにほぼ一定、理想は 0 です。確保の回数が急に増えたフレームは、何かがおかしいことを示します。

- 毎フレーム `std::string` を作って捨てている
- 毎フレーム `std::vector` を作り直している（`reserve` も `clear` での使い回しもしていない）
- ロードの処理が、気づかないうちにゲームの最中に走っている

**`Allocators/include/gmem/FrameAllocationMonitor.h`**（新規）

```cpp
#pragma once

#include "gmem/MemoryTracking.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace gmem {

//------------------------------------------------------------------------------
// FrameAllocationMonitor
//   フレームごとの確保の回数を見張る。
//   ゲームが安定して動いているときは、汎用ヒープからの確保の回数は、フレームごとにほぼ一定（理想は 0）になる。
//   回数が急に増えたフレームは、ロードの途中か、どこかでうっかり確保を繰り返している（たとえば、
//   毎フレーム std::string を作っている）ことを示す。
//   - Watch でノードを登録し、EndFrame を 1 フレームに 1 回呼ぶ
//   - 前の EndFrame からの確保の回数を記録し、上限を超えたら LimitHandler を呼ぶ
//   - 直近 kHistorySize フレームの履歴を持つ（グラフを描くのに使う）
//   EndFrame はメインスレッドから呼ぶこと。
//------------------------------------------------------------------------------

class FrameAllocationMonitor
{
public:
    static constexpr std::size_t kMaxWatches = 16;
    static constexpr std::size_t kHistorySize = 128;

    using LimitHandler = void (*)(std::string_view name, std::uint64_t frame, std::uint64_t allocations,
                                  std::uint64_t limit);

    struct Summary
    {
        std::string_view name;
        std::uint64_t lastFrame = 0;      // 直前のフレームの回数
        double average = 0.0;             // 履歴の平均
        std::uint64_t max = 0;            // 履歴の最大
        std::uint64_t overLimitFrames = 0; // 上限を超えたフレームの数（これまでの合計）
    };

    FrameAllocationMonitor() noexcept;

    // node（子を含む）の確保の回数を見張る。limit は 1 フレームの上限（0 なら記録だけ）
    bool Watch(const MemoryNode& node, std::uint64_t limit = 0) noexcept;

    // グローバルな operator new の回数を見張る（第25章の GMEM_DEFINE_GLOBAL_NEW_HOOKS が必要）
    bool WatchGlobalNew(std::uint64_t limit = 0) noexcept;

    // フレームの終わりに呼ぶ
    void EndFrame() noexcept;

    void SetLimitHandler(LimitHandler handler) noexcept
    {
        m_handler = handler;
    }

    [[nodiscard]] std::uint64_t FrameCount() const noexcept
    {
        return m_frameCount;
    }

    [[nodiscard]] std::size_t WatchCount() const noexcept
    {
        return m_watchCount;
    }

    [[nodiscard]] Summary GetSummary(std::size_t watchIndex) const noexcept;

    // watchIndex の、framesAgo フレーム前の回数（0 が直前のフレーム）。履歴になければ 0
    [[nodiscard]] std::uint64_t History(std::size_t watchIndex, std::size_t framesAgo) const noexcept;

    // すべての見張りの要約を書き出す
    void Dump(std::FILE* out) const;

private:
    struct WatchEntry
    {
        const MemoryNode* node = nullptr; // nullptr ならグローバルな new
        std::string_view name;
        std::uint64_t limit = 0;
        std::uint64_t lastTotal = 0;
        std::uint64_t overLimitFrames = 0;
        std::array<std::uint32_t, kHistorySize> history{};
    };

    bool AddWatch(const MemoryNode* node, std::string_view name, std::uint64_t limit) noexcept;
    [[nodiscard]] static std::uint64_t ReadTotal(const WatchEntry& entry) noexcept;

    std::array<WatchEntry, kMaxWatches> m_watches{};
    std::size_t m_watchCount = 0;
    std::uint64_t m_frameCount = 0;
    LimitHandler m_handler;
};

} // namespace gmem
```


**`Allocators/src/FrameAllocationMonitor.cpp`**（新規）

```cpp
#include "gmem/FrameAllocationMonitor.h"

#include "gmem/GlobalNewHook.h"

#include <algorithm>
#include <format>
#include <limits>

namespace gmem {

namespace {

void DefaultLimitHandler(std::string_view name, std::uint64_t frame, std::uint64_t allocations, std::uint64_t limit)
{
    std::fprintf(stderr, "フレーム %llu：%.*s の確保が %llu 回あり、上限 %llu 回を超えました\n",
                 static_cast<unsigned long long>(frame), static_cast<int>(name.size()), name.data(),
                 static_cast<unsigned long long>(allocations), static_cast<unsigned long long>(limit));
}

} // namespace

FrameAllocationMonitor::FrameAllocationMonitor() noexcept : m_handler(&DefaultLimitHandler) {}

bool FrameAllocationMonitor::Watch(const MemoryNode& node, std::uint64_t limit) noexcept
{
    return AddWatch(&node, node.Name(), limit);
}

bool FrameAllocationMonitor::WatchGlobalNew(std::uint64_t limit) noexcept
{
    return AddWatch(nullptr, "operator new", limit);
}

bool FrameAllocationMonitor::AddWatch(const MemoryNode* node, std::string_view name, std::uint64_t limit) noexcept
{
    if (m_watchCount == kMaxWatches)
    {
        return false;
    }
    WatchEntry& entry = m_watches[m_watchCount++];
    entry = WatchEntry{};
    entry.node = node;
    entry.name = name;
    entry.limit = limit;
    entry.lastTotal = ReadTotal(entry); // 登録した時点からの回数を数える
    return true;
}

std::uint64_t FrameAllocationMonitor::ReadTotal(const WatchEntry& entry) noexcept
{
    return entry.node != nullptr ? entry.node->Stats().totalAllocations : GlobalNewCount();
}

void FrameAllocationMonitor::EndFrame() noexcept
{
    const std::size_t slot = static_cast<std::size_t>(m_frameCount % kHistorySize);
    for (std::size_t i = 0; i < m_watchCount; ++i)
    {
        WatchEntry& entry = m_watches[i];
        const std::uint64_t total = ReadTotal(entry);
        const std::uint64_t count = total - entry.lastTotal;
        entry.lastTotal = total;
        entry.history[slot] = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(count, std::numeric_limits<std::uint32_t>::max()));
        if (entry.limit != 0 && count > entry.limit)
        {
            ++entry.overLimitFrames;
            m_handler(entry.name, m_frameCount, count, entry.limit);
        }
    }
    ++m_frameCount;
}

std::uint64_t FrameAllocationMonitor::History(std::size_t watchIndex, std::size_t framesAgo) const noexcept
{
    if (watchIndex >= m_watchCount || framesAgo >= kHistorySize || framesAgo >= m_frameCount)
    {
        return 0;
    }
    const std::size_t slot = static_cast<std::size_t>((m_frameCount - 1 - framesAgo) % kHistorySize);
    return m_watches[watchIndex].history[slot];
}

FrameAllocationMonitor::Summary FrameAllocationMonitor::GetSummary(std::size_t watchIndex) const noexcept
{
    Summary summary;
    if (watchIndex >= m_watchCount)
    {
        return summary;
    }
    const WatchEntry& entry = m_watches[watchIndex];
    summary.name = entry.name;
    summary.overLimitFrames = entry.overLimitFrames;
    summary.lastFrame = History(watchIndex, 0);

    const std::size_t frames = static_cast<std::size_t>(std::min<std::uint64_t>(m_frameCount, kHistorySize));
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const std::uint64_t count = History(watchIndex, i);
        sum += count;
        summary.max = std::max(summary.max, count);
    }
    summary.average = frames == 0 ? 0.0 : static_cast<double>(sum) / static_cast<double>(frames);
    return summary;
}

void FrameAllocationMonitor::Dump(std::FILE* out) const
{
    std::fputs(std::format("{:<20}{:>10}{:>10}{:>10}{:>10}\n", "Watch", "Last", "Avg", "Max", "Over").c_str(), out);
    for (std::size_t i = 0; i < m_watchCount; ++i)
    {
        const Summary s = GetSummary(i);
        std::fputs(std::format("{:<20}{:>10}{:>10.1f}{:>10}{:>10}\n", s.name, s.lastFrame, s.average, s.max,
                               s.overLimitFrames)
                       .c_str(),
                   out);
    }
}

} // namespace gmem
```


使い方は次のとおりです。

```cpp
gmem::FrameAllocationMonitor monitor;
monitor.Watch(gameplayNode, 100); // 1 フレームに 100 回を超えたら知らせる
monitor.WatchGlobalNew(0);        // グローバルな new の回数も記録する

while (running)
{
    UpdateGame();
    RenderFrame();
    monitor.EndFrame();
}
```

`EndFrame` は、見張っているノードの確保の回数（子を含む）を読み、前のフレームとの差を記録します。直近 128 フレームの履歴を持つので、デバッグ用の画面にグラフとして描けます。

`WatchGlobalNew` は、[第25章](chapter25.md)の `GMEM_DEFINE_GLOBAL_NEW_HOOKS` で置き換えたグローバルな `new` の回数を見張ります。「ゲームの最中は、グローバルな `new` を 0 回にする」という規則を守れているかを、毎フレーム確かめられます。

> **実務の話**　1 フレームあたりの確保の回数は、開発の終盤に急に増えがちです。ゲームプレイのプログラマが、締め切り前に「とりあえず動く」コードを書くからです。毎晩の自動テストで、決まった場面の「1 フレームあたりの確保の回数」を記録し、前日より増えたら知らせる仕組みを作っておくと、問題のコードがコミットされた日を特定できます。

## 27.6 テスト

**`Tests/MemoryTrackingTests.cpp`**（新規）

```cpp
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
```


- `TrackedAllocator<TlsfAllocator>` も、[第7章](chapter07.md)の共通のテストを通ります
- 集計を確かめるテストは、トラッキングが無効な Release では飛ばします。かわりに `PassesThroughWhenDisabled` で、無効なときは何も数えないことを確かめます
- `CountersStayConsistentAcrossThreads` では、8 スレッドで同時に確保と解放を繰り返し、最後に使用量が 0 に戻ることを確かめます
- `GameLikeTraceSnapshot` は、本章のメモリマップを作ったテストです。テストのプロジェクトから、ベンチマークのプロジェクトの `AllocationTrace.h` を相対パスで読み込んで、同じ確保の列を使っています

**`Allocators/Allocators.vcxproj`**（変更）

```diff
@@ -41,24 +41,28 @@
     <ClInclude Include="include\gmem\AtomicLinearAllocator.h" />
     <ClInclude Include="include\gmem\BuddyAllocator.h" />
     <ClInclude Include="include\gmem\Config.h" />
     <ClInclude Include="include\gmem\DebugAllocator.h" />
     <ClInclude Include="include\gmem\DebugFill.h" />
     <ClInclude Include="include\gmem\DoubleEndedStackAllocator.h" />
+    <ClInclude Include="include\gmem\FrameAllocationMonitor.h" />
     <ClInclude Include="include\gmem\FrameAllocator.h" />
     <ClInclude Include="include\gmem\FreeListAllocator.h" />
     <ClInclude Include="include\gmem\GlobalNewHook.h" />
     <ClInclude Include="include\gmem\GuardedPageAllocator.h" />
     <ClInclude Include="include\gmem\HandlePool.h" />
     <ClInclude Include="include\gmem\JobSystem.h" />
     <ClInclude Include="include\gmem\LinearAllocator.h" />
     <ClInclude Include="include\gmem\Lock.h" />
     <ClInclude Include="include\gmem\LockFreePool.h" />
     <ClInclude Include="include\gmem\MallocAllocator.h" />
     <ClInclude Include="include\gmem\MemoryArena.h" />
+    <ClInclude Include="include\gmem\MemoryMap.h" />
     <ClInclude Include="include\gmem\MemoryError.h" />
+    <ClInclude Include="include\gmem\MemoryTag.h" />
+    <ClInclude Include="include\gmem\MemoryTracking.h" />
     <ClInclude Include="include\gmem\New.h" />
     <ClInclude Include="include\gmem\PerWorkerAllocators.h" />
     <ClInclude Include="include\gmem\PoolAllocator.h" />
     <ClInclude Include="include\gmem\RelocatableHeap.h" />
     <ClInclude Include="include\gmem\ScopeStack.h" />
     <ClInclude Include="include\gmem\SizeClassAllocator.h" />
@@ -78,20 +82,23 @@
   </ItemGroup>
   <ItemGroup>
     <ClCompile Include="src\Assert.cpp" />
     <ClCompile Include="src\AtomicLinearAllocator.cpp" />
     <ClCompile Include="src\BuddyAllocator.cpp" />
     <ClCompile Include="src\DoubleEndedStackAllocator.cpp" />
+    <ClCompile Include="src\FrameAllocationMonitor.cpp" />
     <ClCompile Include="src\FrameAllocator.cpp" />
     <ClCompile Include="src\FreeListAllocator.cpp" />
     <ClCompile Include="src\GlobalNewHook.cpp" />
     <ClCompile Include="src\GuardedPageAllocator.cpp" />
     <ClCompile Include="src\LinearAllocator.cpp" />
     <ClCompile Include="src\Lock.cpp" />
     <ClCompile Include="src\LockFreePool.cpp" />
     <ClCompile Include="src\MemoryArena.cpp" />
+    <ClCompile Include="src\MemoryMap.cpp" />
+    <ClCompile Include="src\MemoryTracking.cpp" />
     <ClCompile Include="src\PerWorkerAllocators.cpp" />
     <ClCompile Include="src\PoolAllocator.cpp" />
     <ClCompile Include="src\RelocatableHeap.cpp" />
     <ClCompile Include="src\SizeClassAllocator.cpp" />
     <ClCompile Include="src\StackAllocator.cpp" />
     <ClCompile Include="src\ThreadCachedPool.cpp" />
```


**`Tests/Tests.vcxproj`**（変更）

```diff
@@ -54,12 +54,13 @@
     <ClCompile Include="Learning\MemoryBasicsTests.cpp" />
     <ClCompile Include="LinearAllocatorTests.cpp" />
     <ClCompile Include="LockFreePoolTests.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MallocAllocatorTests.cpp" />
     <ClCompile Include="MemoryArenaTests.cpp" />
+    <ClCompile Include="MemoryTrackingTests.cpp" />
     <ClCompile Include="MultiThreadVerificationTests.cpp" />
     <ClCompile Include="NewAndScopeTests.cpp" />
     <ClCompile Include="PoolAllocatorTests.cpp" />
     <ClCompile Include="RelocatableHeapTests.cpp" />
     <ClCompile Include="SizeClassAllocatorTests.cpp" />
     <ClCompile Include="StackAllocatorTests.cpp" />
```


| 構成 | 実行したテスト | 成功 | スキップ |
|---|---|---|---|
| Debug | 469 | 454 | 15 |
| Profile | 469 | 449 | 20 |
| Release | 469 | 407 | 62 |

## 27.7 ベンチマーク

**`Benchmarks/MemoryTrackingBenchmarks.cpp`**（新規）

```cpp
#include "AllocatorBenchmarks.h"

#include "gmem/MemoryArena.h"
#include "gmem/MemoryTracking.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <array>

using namespace gmem::literals;

namespace {

// TLSF を TrackedAllocator で包んだもの。第13章の TlsfEnv と同じ条件の領域を使う
template <gmem::NodeThreading Threading>
struct TrackedTlsfEnvT
{
    TrackedTlsfEnvT()
        : region([this] {
              (void)arena.Initialize({.reserveSize = 128_MiB});
              return *arena.CreateRegion({.name = "TrackedTlsf", .size = 64_MiB, .prefault = true});
          }()),
          allocator(node, *region)
    {
    }

    gmem::TrackedAllocator<gmem::TlsfAllocator>& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::MemoryNode root{"Root"};
    gmem::MemoryNode node{"Heap", &root, 0, Threading};
    gmem::TrackedAllocator<gmem::TlsfAllocator> allocator;
};

using TrackedTlsfEnv = TrackedTlsfEnvT<gmem::NodeThreading::MultiThread>;
using TrackedTlsfSingleThreadEnv = TrackedTlsfEnvT<gmem::NodeThreading::SingleThread>;

// カウンタの更新だけのコスト。全スレッドが同じノードを更新する場合
void BM_NodeCounters_SharedNode(benchmark::State& state)
{
    static gmem::MemoryNode node("Shared");
    for (auto _ : state)
    {
        node.OnAllocate(64, gmem::MemoryTag::Untagged);
        node.OnDeallocate(64, gmem::MemoryTag::Untagged);
    }
    state.SetItemsProcessed(state.iterations());
}

// カウンタの更新だけのコスト。スレッドごとに別のノードを更新する場合
void BM_NodeCounters_PerThreadNode(benchmark::State& state)
{
    static gmem::MemoryNode root("Root");
    static std::array<gmem::MemoryNode, 8> nodes = [] {
        return std::array<gmem::MemoryNode, 8>{
            gmem::MemoryNode{"T0", &root}, gmem::MemoryNode{"T1", &root}, gmem::MemoryNode{"T2", &root},
            gmem::MemoryNode{"T3", &root}, gmem::MemoryNode{"T4", &root}, gmem::MemoryNode{"T5", &root},
            gmem::MemoryNode{"T6", &root}, gmem::MemoryNode{"T7", &root},
        };
    }();
    gmem::MemoryNode& node = nodes[static_cast<std::size_t>(state.thread_index()) % nodes.size()];
    for (auto _ : state)
    {
        node.OnAllocate(64, gmem::MemoryTag::Untagged);
        node.OnDeallocate(64, gmem::MemoryTag::Untagged);
    }
    state.SetItemsProcessed(state.iterations());
}

} // namespace

GMEM_ALLOCATOR_BENCHMARKS(TrackedTlsfEnv);
GMEM_ALLOCATOR_BENCHMARKS(TrackedTlsfSingleThreadEnv);
BENCHMARK(BM_NodeCounters_SharedNode)->ThreadRange(1, 8)->UseRealTime();
BENCHMARK(BM_NodeCounters_PerThreadNode)->ThreadRange(1, 8)->UseRealTime();
```


**`Benchmarks/Benchmarks.vcxproj`**（変更）

```diff
@@ -52,12 +52,13 @@
     <ClCompile Include="Learning\ConcurrencyBenchmarks.cpp" />
     <ClCompile Include="Learning\MemoryBasicsBenchmarks.cpp" />
     <ClCompile Include="LinearAllocatorBenchmarks.cpp" />
     <ClCompile Include="LockFreePoolBenchmarks.cpp" />
     <ClCompile Include="main.cpp" />
     <ClCompile Include="MemoryArenaBenchmarks.cpp" />
+    <ClCompile Include="MemoryTrackingBenchmarks.cpp" />
     <ClCompile Include="MultiThreadComparisonBenchmarks.cpp" />
     <ClCompile Include="NewAndScopeBenchmarks.cpp" />
     <ClCompile Include="PoolAllocatorBenchmarks.cpp" />
     <ClCompile Include="RelocatableHeapBenchmarks.cpp" />
     <ClCompile Include="SizeClassAllocatorBenchmarks.cpp" />
     <ClCompile Include="StackAllocatorBenchmarks.cpp" />
```


```powershell
.\Out\bin\x64\Profile\Benchmarks.exe --benchmark_filter="TrackedTlsf|NodeCounters|<TlsfEnv>" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true
```

Profile のビルドでの、TLSF との比較です（3 回の平均）。

| ベンチマーク | TLSF | Tracked（MultiThread） | Tracked（SingleThread） |
|---|---|---|---|
| 確保と解放（64 B） | 14.4 ns | 39.8 ns | 20.1 ns |
| 1000 個 LIFO | 14.6 µs | 40.5 µs | 19.1 µs |
| ゲームを模した確保の列 | 1,661 µs | 2,368 µs | 1,984 µs |

ゲームを模した確保の列では、`SingleThread` のノードで 19% の増加です。確保そのものの時間に、キャッシュミスなどほかのコストが加わるので、カウンタのコストの割合は小さくなります。Profile のビルドで常に有効にしておける範囲です。

## まとめ

- 計測の単位を `MemoryNode` としてアロケータから切り離し、`TrackedAllocator<A>` でつないだ。使用量は「利用者が求めた大きさ」で数える
- アトミックな加算は、競合がなくても 1 回数 ns かかる。1 つのスレッドだけが更新するノードは `SingleThread` にして、普通の読み書きで更新する
- 同じカウンタを複数のスレッドが更新すると、8 スレッドで 23 倍遅くなる。ノードはスレッドごとに分け、親への集計は読むときに行う
- メモリタグで、アロケータとは別の軸（何のために使ったか）で集計した。`ScopedMemoryTag` で、呼び出し先を変えずにタグを付けられる
- 予算は、自分だけの予算（確保のたび）と、子を含めた予算（フレームに 1 回）の 2 段で確かめる。超えてもゲームは止めない
- メモリマップで、ヒープの中の断片化を絵にした。同じ使用量でも、TLSF と First-Fit で散らばり方が大きく違う
- フレームごとの確保の回数を見張り、急に増えたフレームを知らせる
