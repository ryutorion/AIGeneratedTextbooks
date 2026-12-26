#include "RenderQueue.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace mini {

namespace {

// 1 つのジョブが作ったコマンドの範囲
struct JobOutput
{
    RenderCommand* commands = nullptr;
    std::size_t count = 0;
};

constexpr std::size_t kObjectsPerJob = 512;

} // namespace

std::span<RenderCommand> BuildRenderQueue(std::span<const SceneObject> objects, const Camera& camera,
                                          gmem::JobSystem& jobs, gmem::PerWorkerFrameAllocator& workerFrames,
                                          gmem::FrameAllocator& mainFrame) noexcept
{
    // ジョブごとの出力の置き場所も、フレームアロケータから確保する
    const std::size_t jobCount = (objects.size() + kObjectsPerJob - 1) / kObjectsPerJob;
    auto* outputs = static_cast<JobOutput*>(mainFrame.Allocate(sizeof(JobOutput) * jobCount, alignof(JobOutput)));
    if (outputs == nullptr)
    {
        return {};
    }
    std::uninitialized_value_construct_n(outputs, jobCount);

    // 1. 並列：見える物を選び、そのワーカーのフレームアロケータにコマンドを書く。
    //    ワーカーごとのアロケータなので、ロックもアトミックな操作もいらない
    jobs.ParallelFor(objects.size(), kObjectsPerJob, [&](std::size_t begin, std::size_t end, std::uint32_t worker) {
        gmem::FrameAllocator& frame = workerFrames.ForWorker(worker);
        // 最大で end - begin 個。先に最大の数で確保し、使わなかった分は捨てる（フレームの終わりに消える）
        auto* commands = static_cast<RenderCommand*>(
            frame.Allocate(sizeof(RenderCommand) * (end - begin), alignof(RenderCommand)));
        if (commands == nullptr)
        {
            return; // 予算を超えた：このジョブの分は描かない
        }
        std::size_t count = 0;
        for (std::size_t i = begin; i < end; ++i)
        {
            const SceneObject& object = objects[i];
            float distanceSquared = 0.0f;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float d = object.position[axis] - camera.position[axis];
                distanceSquared += d * d;
            }
            const float limit = camera.viewDistance + object.radius;
            if (distanceSquared > limit * limit)
            {
                continue; // 遠すぎる
            }
            const auto depth = static_cast<std::uint64_t>(std::min(distanceSquared, 65535.0f));
            commands[count++] = RenderCommand{
                (std::uint64_t{object.materialId} << 48) | (std::uint64_t{object.meshId & 0xFFFFFF} << 24) | depth,
                static_cast<std::uint32_t>(i), object.meshId};
        }
        outputs[begin / kObjectsPerJob] = JobOutput{commands, count};
    });

    // 2. メインスレッド：ジョブの出力を 1 つの配列にまとめ、キーで並べ替える
    std::size_t total = 0;
    for (std::size_t j = 0; j < jobCount; ++j)
    {
        total += outputs[j].count;
    }
    auto* merged = static_cast<RenderCommand*>(mainFrame.Allocate(sizeof(RenderCommand) * total, alignof(RenderCommand)));
    if (merged == nullptr)
    {
        return {};
    }
    std::size_t offset = 0;
    for (std::size_t j = 0; j < jobCount; ++j)
    {
        if (outputs[j].count != 0)
        {
            std::memcpy(merged + offset, outputs[j].commands, sizeof(RenderCommand) * outputs[j].count);
            offset += outputs[j].count;
        }
    }
    // std::sort は追加のメモリを確保しない（std::stable_sort は確保することがある）
    std::sort(merged, merged + total, [](const RenderCommand& a, const RenderCommand& b) { return a.sortKey < b.sortKey; });
    return {merged, total};
}

} // namespace mini
