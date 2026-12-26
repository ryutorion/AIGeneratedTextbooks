#include "AllocatorBenchmarks.h"

#include "gmem/LinearAllocator.h"
#include "gmem/New.h"
#include "gmem/ScopeStack.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <memory>
#include <vector>

using namespace gmem::literals;

namespace {

// デストラクタで後片付けをするオブジェクト（デストラクタが空でない型）
struct Particle
{
    float position[3]{};
    float velocity[3]{};
    int* counter;

    explicit Particle(int* c) : counter(c) {}
    ~Particle() { ++*counter; }
};

constexpr int kObjects = 1000;

// 1000 個のオブジェクトを作って、全部を壊す：グローバルな new / delete
void BM_Objects_GlobalNewDelete(benchmark::State& state)
{
    int destroyed = 0;
    std::vector<Particle*> objects(kObjects);
    for (auto _ : state)
    {
        for (auto& p : objects)
        {
            p = new Particle(&destroyed);
        }
        for (auto* p : objects)
        {
            delete p;
        }
    }
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_GlobalNewDelete);

// gmem::New / Delete + TLSF
void BM_Objects_NewDeleteTlsf(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    gmem::TlsfAllocator heap(buffer.data(), buffer.size());
    int destroyed = 0;
    std::vector<Particle*> objects(kObjects);
    for (auto _ : state)
    {
        for (auto& p : objects)
        {
            p = gmem::New<Particle>(heap, &destroyed);
        }
        for (auto* p : objects)
        {
            gmem::Delete(heap, p);
        }
    }
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_NewDeleteTlsf);

// ScopeStack：作るのはリニアアロケータ、壊すのはスコープの終わりにまとめて
void BM_Objects_ScopeStack(benchmark::State& state)
{
    std::vector<std::byte> buffer(4_MiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    int destroyed = 0;
    for (auto _ : state)
    {
        gmem::ScopeStack scope(linear);
        for (int i = 0; i < kObjects; ++i)
        {
            benchmark::DoNotOptimize(scope.New<Particle>(&destroyed));
        }
    } // ここで 1000 個のデストラクタが呼ばれ、メモリが巻き戻される
    benchmark::DoNotOptimize(destroyed);
    state.SetItemsProcessed(state.iterations() * kObjects);
}
BENCHMARK(BM_Objects_ScopeStack);

} // namespace
