#pragma once

// 第28章 ケーススタディ：描画コマンドの生成（フレームアロケータ + ジョブ）
//   描画コマンドは、毎フレーム作って、GPU に渡したら捨てる。数は毎フレーム変わる。
//   → ワーカーごとのフレームアロケータに並列に書き、メインスレッドのフレームアロケータでまとめる。
//     解放のコードは1行もない。フレームが進むと、まとめて捨てられる。

#include "gmem/FrameAllocator.h"
#include "gmem/JobSystem.h"
#include "gmem/PerWorkerAllocators.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace mini {

// レベルに置かれた物（LevelLoader がレベルのスタックに作る）
struct SceneObject
{
    float position[3];
    float radius;
    std::uint32_t meshId;
    std::uint32_t materialId;
};

struct RenderCommand
{
    std::uint64_t sortKey; // マテリアル → メッシュ → 距離の順に並べるためのキー
    std::uint32_t objectIndex;
    std::uint32_t meshId;
};

struct Camera
{
    float position[3];
    float viewDistance;
};

// 見える物の描画コマンドを作り、並べ替えて返す。
// 返す配列は mainFrame から確保するので、次に同じバッファが使い回されるまで（2 フレーム）有効
[[nodiscard]] std::span<RenderCommand> BuildRenderQueue(std::span<const SceneObject> objects, const Camera& camera,
                                                        gmem::JobSystem& jobs,
                                                        gmem::PerWorkerFrameAllocator& workerFrames,
                                                        gmem::FrameAllocator& mainFrame) noexcept;

} // namespace mini
