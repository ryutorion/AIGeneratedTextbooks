#include "AllocatorBenchmarks.h"

#include "gmem/HandlePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

using namespace gmem::literals;

namespace {

// 64 バイトのブロックのプール
struct PoolEnv
{
    PoolEnv()
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        region = *arena.CreateRegion({.name = "Pool", .size = 64_MiB, .prefault = true});
        allocator = gmem::PoolAllocator(*region, 64, 16);
    }

    gmem::PoolAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::PoolAllocator allocator;
};

//------------------------------------------------------------------------------
// パーティクル：64 バイトのオブジェクトが kLive 個生きていて、
// 毎フレーム、ランダムに選んだ 10% が消え、同じ数が新しく生まれる。
//------------------------------------------------------------------------------

constexpr std::size_t kLive = 10'000;
constexpr std::size_t kTurnover = kLive / 10;

struct Particle
{
    float position[3];
    float velocity[3];
    float life;
    std::uint32_t color;
    std::byte padding[32];
};
static_assert(sizeof(Particle) == 64);

const std::vector<std::uint32_t>& GetVictims()
{
    // 各フレームで消すパーティクルの番号（同じフレームの中では重複しない）
    static const std::vector<std::uint32_t> victims = [] {
        std::vector<std::uint32_t> result;
        std::mt19937 rng(9);
        std::vector<std::uint32_t> order(kLive);
        for (int frame = 0; frame < 64; ++frame)
        {
            for (std::uint32_t i = 0; i < kLive; ++i)
            {
                order[i] = i;
            }
            std::shuffle(order.begin(), order.end(), rng);
            result.insert(result.end(), order.begin(), order.begin() + kTurnover);
        }
        return result;
    }();
    return victims;
}

template <class Env>
void BM_Particles(benchmark::State& state)
{
    const auto& victims = GetVictims();
    Env env;
    auto& allocator = env.Get();
    std::vector<Particle*> particles(kLive);
    for (auto& p : particles)
    {
        p = static_cast<Particle*>(allocator.Allocate(sizeof(Particle), alignof(Particle)));
    }

    std::size_t cursor = 0;
    for (auto _ : state)
    {
        for (std::size_t i = 0; i < kTurnover; ++i)
        {
            const std::uint32_t victim = victims[cursor + i];
            allocator.Deallocate(particles[victim]);
            particles[victim] = static_cast<Particle*>(allocator.Allocate(sizeof(Particle), alignof(Particle)));
            particles[victim]->life = 1.0f;
        }
        cursor = (cursor + kTurnover) % victims.size();

        // 生きているパーティクルを更新する（確保した後のアクセスの速さも含めて測る）
        float total = 0.0f;
        for (Particle* p : particles)
        {
            p->life -= 0.01f;
            total += p->life;
        }
        benchmark::DoNotOptimize(total);
    }
    for (Particle* p : particles)
    {
        allocator.Deallocate(p);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kTurnover));
}

// HandlePool：ポインタの代わりにハンドルで持つ
void BM_Particles_HandlePool(benchmark::State& state)
{
    const auto& victims = GetVictims();
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 128_MiB});
    gmem::ArenaRegion* region = *arena.CreateRegion({.name = "Handles", .size = 64_MiB, .prefault = true});
    gmem::HandlePool<Particle> pool(region->Base(), region->Size());

    std::vector<gmem::PoolHandle> particles(kLive);
    for (auto& handle : particles)
    {
        handle = pool.Create();
    }

    std::size_t cursor = 0;
    for (auto _ : state)
    {
        for (std::size_t i = 0; i < kTurnover; ++i)
        {
            const std::uint32_t victim = victims[cursor + i];
            pool.Destroy(particles[victim]);
            particles[victim] = pool.Create();
            pool.Get(particles[victim])->life = 1.0f;
        }
        cursor = (cursor + kTurnover) % victims.size();

        float total = 0.0f;
        for (const gmem::PoolHandle handle : particles)
        {
            Particle* p = pool.Get(handle); // ハンドルからポインタへの変換（世代の確認）が毎回入る
            p->life -= 0.01f;
            total += p->life;
        }
        benchmark::DoNotOptimize(total);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kTurnover));
}

} // namespace

using gmem::bench::BM_AllocDealloc;
using gmem::bench::BM_Batch_FIFO;
using gmem::bench::BM_Batch_LIFO;
using gmem::bench::BM_ListTraversal;
using gmem::bench::MallocEnv;

// プールは解放の順番を問わないので、FIFO も測れる。大きさは 64 バイトに固定する
BENCHMARK_TEMPLATE(BM_AllocDealloc, PoolEnv)->Arg(64);
BENCHMARK_TEMPLATE(BM_Batch_LIFO, PoolEnv)->Arg(1000);
BENCHMARK_TEMPLATE(BM_Batch_FIFO, PoolEnv)->Arg(1000);

BENCHMARK_TEMPLATE(BM_Particles, MallocEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_Particles, PoolEnv)->Unit(benchmark::kMicrosecond);
BENCHMARK(BM_Particles_HandlePool)->Unit(benchmark::kMicrosecond);

BENCHMARK_TEMPLATE(BM_ListTraversal, PoolEnv)->Arg(200'000)->Unit(benchmark::kMicrosecond);
