// 第3章の学習ベンチマーク。
// キャッシュとページフォールトが速さにどれだけ影響するかを確かめる。

#include <benchmark/benchmark.h>

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

namespace {

// 1 キャッシュライン（64 バイト）に 1 つずつ置く「次の要素の番号」
struct alignas(64) Node
{
    std::uint32_t next;
};

// 0 → 1 → 2 → … の順につながったリスト（順番どおりのアクセス）
std::vector<Node> MakeSequentialChain(std::size_t count)
{
    std::vector<Node> nodes(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        nodes[i].next = static_cast<std::uint32_t>((i + 1) % count);
    }
    return nodes;
}

// ランダムな順につながったリスト（飛び飛びのアクセス）
std::vector<Node> MakeRandomChain(std::size_t count)
{
    std::vector<std::uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0u);
    std::shuffle(order.begin() + 1, order.end(), std::mt19937{12345});

    std::vector<Node> nodes(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        nodes[order[i]].next = order[(i + 1) % count];
    }
    return nodes;
}

void RunChase(benchmark::State& state, const std::vector<Node>& nodes)
{
    std::uint32_t index = 0;
    for (auto _ : state)
    {
        // 次の番号は、今の要素を読むまで分からない
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            index = nodes[index].next;
        }
        benchmark::DoNotOptimize(index);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(nodes.size()));
    state.counters["KiB"] = static_cast<double>(nodes.size() * sizeof(Node)) / 1024.0;
}

} // namespace

// 3.4 キャッシュ：データの大きさとアクセス順による違い
static void BM_PointerChase_Sequential(benchmark::State& state)
{
    const auto nodes = MakeSequentialChain(static_cast<std::size_t>(state.range(0)));
    RunChase(state, nodes);
}
BENCHMARK(BM_PointerChase_Sequential)->RangeMultiplier(8)->Range(256, 1 << 20);

static void BM_PointerChase_Random(benchmark::State& state)
{
    const auto nodes = MakeRandomChain(static_cast<std::size_t>(state.range(0)));
    RunChase(state, nodes);
}
BENCHMARK(BM_PointerChase_Random)->RangeMultiplier(8)->Range(256, 1 << 20);

// 3.1 仮想メモリ：コミットしたばかりのページに初めて触れるコスト（ページフォールト）
static void BM_TouchPages_FirstTouch(benchmark::State& state)
{
    constexpr std::size_t kPage = 4096;
    const auto pageCount = static_cast<std::size_t>(state.range(0));
    const std::size_t size = pageCount * kPage;

    for (auto _ : state)
    {
        state.PauseTiming();
        auto* p = static_cast<std::byte*>(::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        state.ResumeTiming();

        for (std::size_t i = 0; i < size; i += kPage)
        {
            p[i] = std::byte{1};
        }
        benchmark::ClobberMemory();

        state.PauseTiming();
        ::VirtualFree(p, 0, MEM_RELEASE);
        state.ResumeTiming();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(pageCount));
}
BENCHMARK(BM_TouchPages_FirstTouch)->Arg(256);

// 比較用：すでに触れたことのあるページに書き込むコスト
static void BM_TouchPages_AlreadyTouched(benchmark::State& state)
{
    constexpr std::size_t kPage = 4096;
    const auto pageCount = static_cast<std::size_t>(state.range(0));
    const std::size_t size = pageCount * kPage;

    auto* p = static_cast<std::byte*>(::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    std::fill_n(p, size, std::byte{0});

    for (auto _ : state)
    {
        for (std::size_t i = 0; i < size; i += kPage)
        {
            p[i] = std::byte{1};
        }
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(pageCount));
    ::VirtualFree(p, 0, MEM_RELEASE);
}
BENCHMARK(BM_TouchPages_AlreadyTouched)->Arg(256);
