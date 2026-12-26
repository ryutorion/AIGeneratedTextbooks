#pragma once

#include "gmem/FrameAllocator.h"
#include "gmem/LinearAllocator.h"
#include "gmem/SpinLock.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gmem {

class ArenaRegion;

inline constexpr std::uint32_t kMaxWorkers = 64;

//------------------------------------------------------------------------------
// PerWorkerFrameAllocator
//   ワーカーごとに独立したフレームアロケータ（第10章）を持つ。
//   各ワーカーは自分のアロケータだけを使うので、同期はまったく要らない。
//   BeginFrame は、どのワーカーも動いていないフレームの区切りで、メインスレッドから呼ぶ。
//------------------------------------------------------------------------------

class PerWorkerFrameAllocator
{
public:
    // 領域を workerCount 個に等分し、それぞれを frameCount 個のバッファのフレームアロケータにする。
    // 全体がコミット済みの領域（Upfront）を渡すこと
    PerWorkerFrameAllocator(ArenaRegion& region, std::uint32_t workerCount, std::uint32_t frameCount = 2) noexcept;

    PerWorkerFrameAllocator(const PerWorkerFrameAllocator&) = delete;
    PerWorkerFrameAllocator& operator=(const PerWorkerFrameAllocator&) = delete;

    // ワーカー worker が使うアロケータ。そのワーカーのスレッドからだけ使うこと
    [[nodiscard]] FrameAllocator& ForWorker(std::uint32_t worker) noexcept
    {
        GMEM_ASSERT(worker < m_workerCount, "ワーカーの番号が範囲外です");
        return m_allocators[worker].value;
    }

    // 全ワーカーのフレームを進める
    void BeginFrame() noexcept;

    // 全ワーカーの中で、1フレームに最も多く使ったバイト数
    [[nodiscard]] std::size_t PeakPerFrame() const noexcept;

    [[nodiscard]] std::uint32_t WorkerCount() const noexcept
    {
        return m_workerCount;
    }

private:
    std::uint32_t m_workerCount = 0;
    std::array<CacheAligned<FrameAllocator>, kMaxWorkers> m_allocators{};
};

//------------------------------------------------------------------------------
// WorkerScratch
//   ワーカーごとの作業用のリニアアロケータ。ジョブの中で LinearScope と組み合わせて、
//   ジョブが終わるまでの一時データに使う。ジョブが終わると、スコープで巻き戻される。
//------------------------------------------------------------------------------

class WorkerScratch
{
public:
    // 領域を workerCount 個に等分する。OnDemand の領域は使えない（各ワーカーの領域が途中から始まるため）
    WorkerScratch(ArenaRegion& region, std::uint32_t workerCount) noexcept;

    WorkerScratch(const WorkerScratch&) = delete;
    WorkerScratch& operator=(const WorkerScratch&) = delete;

    [[nodiscard]] LinearAllocator& ForWorker(std::uint32_t worker) noexcept
    {
        GMEM_ASSERT(worker < m_workerCount, "ワーカーの番号が範囲外です");
        return m_allocators[worker].value;
    }

    // 全ワーカーの中で、最も多く使ったバイト数
    [[nodiscard]] std::size_t PeakUsed() const noexcept;

private:
    std::uint32_t m_workerCount = 0;
    std::array<CacheAligned<LinearAllocator>, kMaxWorkers> m_allocators{};
};

} // namespace gmem
