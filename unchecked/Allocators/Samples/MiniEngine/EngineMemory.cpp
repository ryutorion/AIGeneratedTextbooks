#include "EngineMemory.h"

#include <format>
#include <string>

namespace mini {

namespace {

std::string Megabytes(std::size_t bytes)
{
    return std::format("{:.2f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

} // namespace

EngineMemory::~EngineMemory()
{
    Shutdown();
}

bool EngineMemory::Initialize(const EngineMemoryConfig& config) noexcept
{
    m_config = config;

    // 1. アドレス空間を一度だけ予約する。領域の合計に、ガードページと切り上げの余裕を足す
    const std::size_t frameRegionBytes = config.mainFrameBytes * 2;
    const std::size_t workerRegionBytes = config.workerFrameBytes * config.workerCount * 2;
    const std::size_t total = frameRegionBytes + workerRegionBytes + config.levelBytes + config.particleBytes +
                              config.streamingBytes + config.componentBytes + config.generalBytes;
    if (!m_arena.Initialize({.reserveSize = total + 16_MiB}))
    {
        return false;
    }

    // 2. サブシステムごとの領域を切り出す。毎フレーム使う領域は、起動時に全部コミットして、
    //    ページフォールトをゲームの最中に起こさない（prefault）
    using gmem::CommitPolicy;
    auto mainFrameRegion = m_arena.CreateRegion({.name = "MainFrame", .size = frameRegionBytes, .prefault = true});
    auto workerRegion = m_arena.CreateRegion({.name = "WorkerFrames", .size = workerRegionBytes, .prefault = true});
    auto levelRegion = m_arena.CreateRegion(
        {.name = "Level", .size = config.levelBytes, .commitPolicy = CommitPolicy::OnDemand, .commitGranularity = 1_MiB});
    auto particleRegion = m_arena.CreateRegion({.name = "Particles", .size = config.particleBytes, .prefault = true});
    auto streamingRegion = m_arena.CreateRegion({.name = "Streaming", .size = config.streamingBytes});
    auto componentRegion = m_arena.CreateRegion({.name = "Components",
                                                 .size = config.componentBytes,
                                                 .commitPolicy = CommitPolicy::OnDemand,
                                                 .commitGranularity = 256_KiB});
    auto generalRegion = m_arena.CreateRegion({.name = "General", .size = config.generalBytes, .prefault = true});
    if (!mainFrameRegion || !workerRegion || !levelRegion || !particleRegion || !streamingRegion || !componentRegion ||
        !generalRegion)
    {
        m_arena.Shutdown();
        return false;
    }

    // 3. 領域ごとに、使い方に合ったアロケータを作る
    m_mainFrame.emplace(**mainFrameRegion, 2);
    m_workerFrames.emplace(**workerRegion, config.workerCount, 2);
    m_level.emplace(**levelRegion);
    m_particleRegion = *particleRegion; // パーティクルのプールは ParticleSystem が持つ
    m_streaming.emplace(**streamingRegion, config.streamingHandles);
    m_componentChunks.emplace(**componentRegion, kComponentChunkSize, gmem::kCacheLineSize);
    m_general.emplace(m_generalNode, **generalRegion);

    // 4. 計測：汎用ヒープとグローバルな new の、フレームごとの確保回数を見張る
    m_monitor.Watch(m_generalNode, 256);
    m_monitor.WatchGlobalNew(0);
    return true;
}

void EngineMemory::Shutdown() noexcept
{
    if (!m_arena.IsInitialized())
    {
        return;
    }
    // 作ったのと逆の順番で壊す。最後にアリーナが、予約したアドレス空間をまとめて OS に返す
    m_general.reset();
    m_componentChunks.reset();
    m_streaming.reset();
    m_particleRegion = nullptr;
    m_level.reset();
    m_workerFrames.reset();
    m_mainFrame.reset();
    m_arena.Shutdown();
}

void EngineMemory::BeginFrame() noexcept
{
    m_mainFrame->BeginFrame();
    m_workerFrames->BeginFrame();
}

void EngineMemory::EndFrame() noexcept
{
    m_root.CheckBudgets();
    m_monitor.EndFrame();
}

void EngineMemory::DumpReport(std::FILE* out) const
{
    std::fputs("=== 領域（予算・コミット済み） ===\n", out);
    std::fputs(std::format("{:<14}{:>12}{:>12}\n", "Region", "Budget", "Committed").c_str(), out);
    for (const gmem::ArenaRegion& region : m_arena.Regions())
    {
        std::fputs(std::format("{:<14}{:>12}{:>12}\n", region.Name(), Megabytes(region.Size()),
                               Megabytes(region.CommittedSize()))
                       .c_str(),
                   out);
    }

    std::fputs("\n=== アロケータの使用量 ===\n", out);
    std::fputs(std::format("{:<14}{:>14}{:>14}\n", "Allocator", "Peak", "Capacity").c_str(), out);
    auto row = [out](std::string_view name, std::size_t peak, std::size_t capacity) {
        std::fputs(std::format("{:<14}{:>14}{:>14}\n", name, Megabytes(peak), Megabytes(capacity)).c_str(), out);
    };
    row("MainFrame", m_mainFrame->PeakPerFrame(), m_mainFrame->CapacityPerFrame());
    row("WorkerFrame", m_workerFrames->PeakPerFrame(), m_config.workerFrameBytes);
    row("Level", m_level->PeakUsed(), m_level->Capacity());
    row("Streaming*", m_streaming->UsedBytes(), m_streaming->Capacity()); // 再配置可能ヒープはピークを記録しない
    row("Components", m_componentChunks->PeakUsedBlocks() * kComponentChunkSize,
        m_componentChunks->BlockCount() * kComponentChunkSize);
    std::fputs("* Streaming は、ピークではなく今の使用量（死んだブロックを含む）\n", out);

    std::fputs("\n=== 汎用ヒープ（MemoryNode のツリー） ===\n", out);
    gmem::DumpMemoryTree(m_root, out);
    std::fputs("\n=== タグごと ===\n", out);
    gmem::DumpTagBreakdown(m_root, out);
    std::fputs("\n=== フレームごとの確保回数（直近 128 フレーム） ===\n", out);
    m_monitor.Dump(out);
}

} // namespace mini
