// 第28章 小さなゲームエンジンのメモリの構成
//   起動時にメモリを一括で確保し、サブシステムごとに選んだアロケータで、ゲームのループを回す。
//   ループの中では、グローバルな new を一度も使わないことを確かめる。
//
//   MiniEngine.exe [フレーム数]

#include "ComponentArray.h"
#include "EngineMemory.h"
#include "LevelLoader.h"
#include "ParticleSystem.h"
#include "RenderQueue.h"
#include "TextureStreamer.h"

#include "gmem/GlobalNewHook.h"
#include "gmem/JobSystem.h"
#include "gmem/MemoryTag.h"
#include "gmem/New.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <span>

GMEM_DEFINE_GLOBAL_NEW_HOOKS()

namespace {

using namespace gmem::literals;

struct Transform
{
    float position[3];
    float heading;
};

struct Velocity
{
    float linear[3];
};

struct Health
{
    int value;
};

constexpr std::uint32_t kMaxEntities = 65536;

// AI の経路探索を模した、汎用ヒープからの一時的な確保（大きさがばらばらで、同じフレームで返す）
void RunPathfindingRequests(mini::GeneralHeap& heap, std::uint64_t frame)
{
    gmem::ScopedMemoryTag tag(gmem::MemoryTag::AI);
    void* buffers[16];
    for (std::size_t i = 0; i < std::size(buffers); ++i)
    {
        buffers[i] = heap.Allocate(256 + ((frame * 31 + i * 97) % 8) * 512);
    }
    for (void* buffer : buffers)
    {
        heap.Deallocate(buffer);
    }
}

} // namespace

int main(int argc, char** argv)
{
    const std::uint64_t frameCount = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 1800;

    //--------------------------------------------------------------------------
    // 起動シーケンス
    //--------------------------------------------------------------------------
    mini::EngineMemoryConfig config;
    mini::EngineMemory memory;
    if (!memory.Initialize(config))
    {
        std::fputs("メモリの初期化に失敗しました\n", stderr);
        return 1;
    }
    gmem::JobSystem jobs(config.workerCount); // スレッドを作る（グローバルな new を使ってよいのは起動時だけ）
    mini::GeneralHeap& general = memory.General();

    // 汎用ヒープから、起動時に一度だけ確保する管理用の配列
    const std::size_t maxParticles = mini::ParticleSystem::MaxParticles(memory.ParticleRegion().Size());
    mini::Particle** aliveParticles = nullptr;
    std::uint32_t* sparse = nullptr;
    mini::Entity* entities = nullptr;
    {
        gmem::ScopedMemoryTag tag(gmem::MemoryTag::Rendering);
        aliveParticles = gmem::NewArray<mini::Particle*>(general, maxParticles);
    }
    {
        gmem::ScopedMemoryTag tag(gmem::MemoryTag::Gameplay);
        sparse = gmem::NewArray<std::uint32_t>(general, kMaxEntities * 3);
        entities = gmem::NewArray<mini::Entity>(general, kMaxEntities);
    }

    std::uint64_t globalNewInFrames = 0;
    double totalFrameMs = 0.0;
    double maxFrameMs = 0.0;
    std::size_t lastCommandCount = 0;
    {
        mini::ParticleSystem particles(memory.ParticleRegion(), aliveParticles, maxParticles);
        mini::LevelLoader levels(memory.Level());
        mini::TextureStreamer streamer(memory.Streaming());
        mini::ComponentArray<Transform> transforms(memory.ComponentChunks(), {sparse, kMaxEntities});
        mini::ComponentArray<Velocity> velocities(memory.ComponentChunks(), {sparse + kMaxEntities, kMaxEntities});
        mini::ComponentArray<Health> healths(memory.ComponentChunks(), {sparse + 2 * kMaxEntities, kMaxEntities});

        (void)levels.LoadPersistent(8_MiB);
        (void)levels.Load(1, 20'000);

        // エンティティ：番号を順に使い回す。生きているエンティティの一覧は entities[0, entityCount)
        std::uint32_t entityCount = 0;
        std::uint32_t nextEntity = 0;
        auto spawn = [&](std::uint32_t i) {
            while (transforms.Get(nextEntity) != nullptr) // まだ生きている番号は飛ばす
            {
                nextEntity = (nextEntity + 1) % kMaxEntities;
            }
            const mini::Entity e = nextEntity;
            nextEntity = (nextEntity + 1) % kMaxEntities;
            (void)transforms.Add(e, Transform{{static_cast<float>(i % 100), 0.0f, static_cast<float>(i / 100)}, 0.0f});
            (void)velocities.Add(e, Velocity{{1.0f, 0.0f, 0.5f}});
            if (i % 4 == 0)
            {
                (void)healths.Add(e, Health{100});
            }
            entities[entityCount++] = e;
        };
        auto despawn = [&](std::uint32_t listIndex) {
            const mini::Entity e = entities[listIndex];
            transforms.Remove(e);
            velocities.Remove(e);
            if (healths.Get(e) != nullptr)
            {
                healths.Remove(e);
            }
            entities[listIndex] = entities[--entityCount];
        };
        for (std::uint32_t i = 0; i < 20'000; ++i)
        {
            spawn(i);
        }

        //----------------------------------------------------------------------
        // ゲームのループ
        //----------------------------------------------------------------------
        const std::uint64_t globalNewBefore = gmem::GlobalNewCount();
        for (std::uint64_t frame = 0; frame < frameCount; ++frame)
        {
            const auto start = std::chrono::steady_clock::now();
            gmem::ScopedForbidGlobalNew forbidNew; // ループの中でグローバルな new を使ったらアサートで止める
            memory.BeginFrame();
            const float dt = 1.0f / 60.0f;

            // レベルの切り替え：600 フレームごと（スタックを巻き戻して、次のレベルを積む）
            if (frame % 600 == 599)
            {
                (void)levels.Load(levels.Current()->levelId + 1, 15'000 + (frame / 600 % 3) * 5'000);
            }

            // ゲームプレイ：エンティティの出入り、コンポーネントの更新、汎用ヒープの一時的な確保
            {
                gmem::ScopedMemoryTag tag(gmem::MemoryTag::Gameplay);
                const std::uint32_t churn = 200 + static_cast<std::uint32_t>(frame % 7) * 50;
                for (std::uint32_t i = 0; i < churn && entityCount > 0; ++i)
                {
                    despawn(static_cast<std::uint32_t>((frame * 7919 + i * 104729) % entityCount));
                }
                for (std::uint32_t i = 0; i < churn; ++i)
                {
                    spawn(i);
                }
                velocities.ForEach([&](mini::Entity e, Velocity& v) {
                    Transform* t = transforms.Get(e);
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        t->position[axis] += v.linear[axis] * dt;
                    }
                });
                RunPathfindingRequests(general, frame);
            }

            // パーティクル：3 つのエミッタから出して、ワーカーで動かす
            for (std::uint32_t emitter = 0; emitter < 3; ++emitter)
            {
                const float origin[3] = {static_cast<float>(emitter) * 10.0f, 0.0f, 0.0f};
                particles.Emit(400 + (frame % 5) * 100, origin, static_cast<std::uint32_t>(frame * 3 + emitter));
            }
            particles.Update(dt, jobs);

            // 描画コマンド：カメラを少しずつ動かしながら、見える物を集めて並べる
            const float cameraX = static_cast<float>(frame % 1200) * 0.4f;
            const mini::Camera camera{{cameraX, 10.0f, 100.0f}, 150.0f};
            const auto commands = mini::BuildRenderQueue(levels.Current()->objects, camera, jobs,
                                                         memory.WorkerFrames(), memory.MainFrame());
            lastCommandCount = commands.size();

            // ストリーミング：カメラの近くのテクスチャを要求し、少しずつ詰め直す
            const auto firstTexture = static_cast<std::uint32_t>(cameraX / 2.0f);
            for (std::uint32_t k = 0; k < 48; ++k)
            {
                (void)streamer.Request(firstTexture + k, frame);
            }
            streamer.Update(frame, 120, 512_KiB);

            memory.EndFrame();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            totalFrameMs += ms;
            maxFrameMs = std::max(maxFrameMs, ms);        }
        globalNewInFrames = gmem::GlobalNewCount() - globalNewBefore;

        //----------------------------------------------------------------------
        // 結果
        //----------------------------------------------------------------------
        const auto& s = streamer.GetStats();
        std::printf("フレーム数: %llu、平均 %.3f ms、最大 %.3f ms\n", static_cast<unsigned long long>(frameCount),
                    totalFrameMs / static_cast<double>(frameCount), maxFrameMs);
        std::printf("ループの中のグローバルな new: %llu 回\n", static_cast<unsigned long long>(globalNewInFrames));
        std::printf("パーティクル: 生存 %zu、最大 %zu / %zu、出せなかった数 %llu\n", particles.AliveCount(),
                    particles.PeakAlive(), particles.Capacity(), static_cast<unsigned long long>(particles.DroppedCount()));
        std::printf("描画コマンド: 最後のフレーム %zu 個\n", lastCommandCount);
        std::printf("レベル: ロード %u 回\n", levels.LoadCount());
        std::printf("ストリーミング: 読み込み %llu、破棄 %llu、追い出し %llu、失敗 %llu、常駐 %u、少しずつ動かした量 %.1f MB、全体の詰め直し %llu 回\n",
                    static_cast<unsigned long long>(s.loads), static_cast<unsigned long long>(s.releases),
                    static_cast<unsigned long long>(s.evictions),
                    static_cast<unsigned long long>(s.failures), s.resident,
                    static_cast<double>(s.bytesMoved) / (1024.0 * 1024.0), static_cast<unsigned long long>(s.fullDefrags));
        std::printf("コンポーネント: Transform %zu（%zu チャンク）、Velocity %zu（%zu）、Health %zu（%zu）\n\n",
                    transforms.Size(), transforms.ChunkCount(), velocities.Size(), velocities.ChunkCount(),
                    healths.Size(), healths.ChunkCount());
        memory.DumpReport(stdout);
    }

    //--------------------------------------------------------------------------
    // 終了：作ったのと逆の順番で返す
    //--------------------------------------------------------------------------
    gmem::DeleteArray(general, entities);
    gmem::DeleteArray(general, sparse);
    gmem::DeleteArray(general, aliveParticles);
    const auto leftover = memory.Root().Stats();
    if (gmem::kMemoryTrackingEnabled && leftover.currentAllocations != 0)
    {
        std::printf("リーク: %zu 個のブロックが汎用ヒープに残っています\n", leftover.currentAllocations);
        return 1;
    }
    return globalNewInFrames == 0 ? 0 : 1;
}
