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
