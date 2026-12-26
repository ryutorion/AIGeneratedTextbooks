#pragma once

// 第28章 エンジンのメモリの構成。起動時に一度だけ OS からアドレス空間を予約し、
// サブシステムごとの領域に分け、それぞれに合ったアロケータを作る。

#include "gmem/FrameAllocationMonitor.h"
#include "gmem/FrameAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/MemoryTracking.h"
#include "gmem/PerWorkerAllocators.h"
#include "gmem/PoolAllocator.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeLiterals.h"
#include "gmem/StackAllocator.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>

namespace mini {

using namespace gmem::literals;

// 汎用ヒープ：どのスレッドからも使える TLSF。Debug と Profile では使用量を数える
using GeneralHeap = gmem::TrackedAllocator<gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock>>;

// 予算の一覧。実際のゲームでは、プラットフォームごとの設定ファイルから読む
struct EngineMemoryConfig
{
    std::uint32_t workerCount = 4;
    std::size_t mainFrameBytes = 4_MiB;      // メインスレッドのフレームアロケータ（1 フレーム分）
    std::size_t workerFrameBytes = 2_MiB;    // ワーカーごとのフレームアロケータ（1 フレーム分）
    std::size_t levelBytes = 64_MiB;         // レベルのデータ（スタック）
    std::size_t particleBytes = 8_MiB;       // パーティクル（プール）
    std::size_t streamingBytes = 96_MiB;     // テクスチャのストリーミング（再配置可能ヒープ）
    std::uint32_t streamingHandles = 4096;
    std::size_t componentBytes = 32_MiB;     // ECS のコンポーネント（16KB のチャンクのプール）
    std::size_t generalBytes = 32_MiB;       // 汎用ヒープ（TLSF）
};

inline constexpr std::size_t kComponentChunkSize = 16_KiB;

class EngineMemory
{
public:
    EngineMemory() noexcept = default;
    ~EngineMemory();

    EngineMemory(const EngineMemory&) = delete;
    EngineMemory& operator=(const EngineMemory&) = delete;

    // 起動シーケンス：予約 → 領域 → アロケータ → 計測の順に作る。失敗したら false
    bool Initialize(const EngineMemoryConfig& config) noexcept;

    // 作ったのと逆の順番で壊す
    void Shutdown() noexcept;

    // フレームの始まりと終わり（メインスレッドから呼ぶ）
    void BeginFrame() noexcept;
    void EndFrame() noexcept;

    [[nodiscard]] gmem::FrameAllocator& MainFrame() noexcept
    {
        return *m_mainFrame;
    }

    [[nodiscard]] gmem::PerWorkerFrameAllocator& WorkerFrames() noexcept
    {
        return *m_workerFrames;
    }

    [[nodiscard]] gmem::StackAllocator& Level() noexcept
    {
        return *m_level;
    }

    [[nodiscard]] gmem::ArenaRegion& ParticleRegion() noexcept
    {
        return *m_particleRegion;
    }

    [[nodiscard]] gmem::RelocatableHeap& Streaming() noexcept
    {
        return *m_streaming;
    }

    [[nodiscard]] gmem::PoolAllocator& ComponentChunks() noexcept
    {
        return *m_componentChunks;
    }

    [[nodiscard]] GeneralHeap& General() noexcept
    {
        return *m_general;
    }

    [[nodiscard]] gmem::MemoryNode& Root() noexcept
    {
        return m_root;
    }

    [[nodiscard]] gmem::FrameAllocationMonitor& Monitor() noexcept
    {
        return m_monitor;
    }

    // 領域ごとの予算と使用量、汎用ヒープのツリー、タグ、フレームごとの確保回数を書き出す
    void DumpReport(std::FILE* out) const;

private:
    EngineMemoryConfig m_config;
    gmem::MemoryArena m_arena;
    gmem::ArenaRegion* m_particleRegion = nullptr;

    std::optional<gmem::FrameAllocator> m_mainFrame;
    std::optional<gmem::PerWorkerFrameAllocator> m_workerFrames;
    std::optional<gmem::StackAllocator> m_level;
    std::optional<gmem::RelocatableHeap> m_streaming;
    std::optional<gmem::PoolAllocator> m_componentChunks;

    gmem::MemoryNode m_root{"Engine"};
    gmem::MemoryNode m_generalNode{"General", &m_root};
    std::optional<GeneralHeap> m_general;

    gmem::FrameAllocationMonitor m_monitor;
};

} // namespace mini
