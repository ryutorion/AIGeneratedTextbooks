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
