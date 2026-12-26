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
