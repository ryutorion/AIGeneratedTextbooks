// 第29章 断片化耐性の比較（長時間シミュレーション）
//   寿命の違う確保（短い・中くらい・レベルの間ずっと）が混ざった 200 万回の操作を、同じ容量（32MB）の
//   アロケータで流し、ときどき「今、確保できる最大の大きさ」を調べて、断片化の進み方を比べる。
//   環境変数 GMEM_FRAG_CSV にファイル名を指定すると、時系列を CSV で書き出す。

#include "AllocationTrace.h"

#include "gmem/BuddyAllocator.h"
#include "gmem/FreeListAllocator.h"
#include "gmem/MemoryArena.h"
#include "gmem/RelocatableHeap.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <benchmark/benchmark.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <queue>
#include <random>
#include <string>
#include <vector>

using namespace gmem::literals;

namespace {

using gmem::bench::AllocationOp;

constexpr std::size_t kCapacity = 32_MiB; // バディアロケータに合わせて 2 のべき乗にする
constexpr std::size_t kEvents = 2'000'000;
constexpr std::size_t kLevelPeriod = 250'000; // この操作の数ごとに「レベルが切り替わる」
constexpr std::size_t kProbeInterval = 50'000;

//------------------------------------------------------------------------------
// 長時間のトレース
//   70.0%：短い寿命（1〜200 操作後に解放。一時的なバッファ）
//   29.2%：中くらいの寿命（500〜10,000 操作。エンティティ、コンポーネント）
//    0.8%：レベルの寿命（次のレベルの切り替えまで。半分は 4〜32KB の大きめのもの）
//   生きているバイト数のピークは、容量（32MB）の約 6 割になる
//------------------------------------------------------------------------------

struct LongRunTrace
{
    std::vector<AllocationOp> ops;
    std::uint32_t slotCount = 0;
    std::size_t peakLiveBytes = 0;
};

const LongRunTrace& GetLongRunTrace()
{
    static const LongRunTrace trace = [] {
        LongRunTrace result;
        std::mt19937 rng(2029);
        auto between = [&rng](std::uint64_t low, std::uint64_t high) {
            return std::uniform_int_distribution<std::uint64_t>(low, high)(rng);
        };

        struct Death
        {
            std::uint64_t time;
            std::uint32_t slot;
            bool operator>(const Death& other) const noexcept { return time > other.time; }
        };
        std::priority_queue<Death, std::vector<Death>, std::greater<>> deaths;
        std::vector<std::uint32_t> freeSlots;
        std::vector<std::uint32_t> sizes;
        std::size_t live = 0;

        for (std::uint64_t t = 0; result.ops.size() < kEvents; ++t)
        {
            // 寿命が尽きたものを解放する
            while (!deaths.empty() && deaths.top().time <= t)
            {
                const std::uint32_t slot = deaths.top().slot;
                deaths.pop();
                result.ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
                live -= sizes[slot];
                freeSlots.push_back(slot);
            }

            std::uint32_t slot = 0;
            if (freeSlots.empty())
            {
                slot = result.slotCount++;
                sizes.push_back(0);
            }
            else
            {
                slot = freeSlots.back();
                freeSlots.pop_back();
            }

            const auto kind = between(0, 999);
            std::uint32_t size = 0;
            std::uint64_t death = 0;
            if (kind < 700)
            {
                size = gmem::bench::SampleGameLikeSize(rng);
                death = t + between(1, 200);
            }
            else if (kind < 992)
            {
                size = gmem::bench::SampleGameLikeSize(rng);
                death = t + between(500, 10'000);
            }
            else
            {
                size = between(0, 1) == 0 ? gmem::bench::SampleGameLikeSize(rng)
                                          : static_cast<std::uint32_t>(between(4_KiB, 32_KiB));
                death = (t / kLevelPeriod + 1) * kLevelPeriod; // 次のレベルの切り替えで、まとめて解放
            }
            sizes[slot] = size;
            live += size;
            result.peakLiveBytes = std::max(result.peakLiveBytes, live);
            deaths.push({death, slot});
            result.ops.push_back({AllocationOp::Kind::Allocate, slot, size});
        }
        while (!deaths.empty())
        {
            result.ops.push_back({AllocationOp::Kind::Deallocate, deaths.top().slot, 0});
            deaths.pop();
        }
        return result;
    }();
    return trace;
}

//------------------------------------------------------------------------------
// アロケータごとの操作
//------------------------------------------------------------------------------

// Allocate / Deallocate を持つ普通のアロケータ
template <class Heap>
class PointerHeapOps
{
public:
    explicit PointerHeapOps(Heap& heap, std::size_t slots) : m_heap(heap), m_ptrs(slots, nullptr) {}

    bool Allocate(std::uint32_t slot, std::size_t size) noexcept
    {
        m_ptrs[slot] = m_heap.Allocate(size, 16);
        return m_ptrs[slot] != nullptr;
    }

    void Deallocate(std::uint32_t slot) noexcept
    {
        m_heap.Deallocate(m_ptrs[slot]);
        m_ptrs[slot] = nullptr;
    }

    void Tick(std::size_t) noexcept {}

    // 今、確保できる最大の大きさを、二分探索で調べる（確保して、すぐ解放する）
    std::size_t LargestAllocatable() noexcept
    {
        std::size_t low = 0;
        std::size_t high = kCapacity;
        while (high - low > 4_KiB)
        {
            const std::size_t mid = low + (high - low) / 2;
            if (void* p = m_heap.Allocate(mid, 16))
            {
                m_heap.Deallocate(p);
                low = mid;
            }
            else
            {
                high = mid;
            }
        }
        return low;
    }

    std::uint64_t FullDefrags() const noexcept { return 0; }

private:
    Heap& m_heap;
    std::vector<void*> m_ptrs;
};

// 再配置可能ヒープ：ハンドルで参照し、少しずつ詰め直す。末尾に空きがなければ全体を詰め直す
class RelocatableOps
{
public:
    RelocatableOps(gmem::RelocatableHeap& heap, std::size_t slots) : m_heap(heap), m_handles(slots) {}

    bool Allocate(std::uint32_t slot, std::size_t size) noexcept
    {
        gmem::HeapHandle handle = m_heap.Allocate(size);
        if (handle.IsNull() && m_heap.DeadBytes() >= size)
        {
            m_heap.DefragmentAll();
            ++m_fullDefrags;
            handle = m_heap.Allocate(size);
        }
        m_handles[slot] = handle;
        return !handle.IsNull();
    }

    void Deallocate(std::uint32_t slot) noexcept
    {
        m_heap.Free(m_handles[slot]);
        m_handles[slot] = {};
    }

    // 256 操作ごとに、最大 256KB だけ詰め直す（ゲームなら 1 フレームに 1 回）
    void Tick(std::size_t event) noexcept
    {
        if (event % 256 == 0)
        {
            (void)m_heap.Defragment(256_KiB);
        }
    }

    // 確保は常に末尾から切り出すので、末尾の空きが確保できる最大の大きさ
    std::size_t LargestAllocatable() const noexcept
    {
        return m_heap.Capacity() - m_heap.UsedBytes();
    }

    std::uint64_t FullDefrags() const noexcept { return m_fullDefrags; }

private:
    gmem::RelocatableHeap& m_heap;
    std::vector<gmem::HeapHandle> m_handles;
    std::uint64_t m_fullDefrags = 0;
};

//------------------------------------------------------------------------------
// 流して、数える
//------------------------------------------------------------------------------

std::FILE* OpenCsv()
{
    std::size_t length = 0;
    char path[260]{};
    if (::getenv_s(&length, path, sizeof(path), "GMEM_FRAG_CSV") != 0 || length == 0)
    {
        return nullptr;
    }
    std::FILE* file = nullptr;
    return fopen_s(&file, path, "a") == 0 ? file : nullptr;
}

template <class Ops>
void RunLongRun(benchmark::State& state, Ops& ops, const char* name)
{
    const LongRunTrace& trace = GetLongRunTrace();
    std::vector<std::uint32_t> liveSize(trace.slotCount, 0);
    std::FILE* csv = OpenCsv();

    std::uint64_t failures = 0;
    double largestSum = 0.0;
    std::size_t largestMin = kCapacity;
    double fragmentationSum = 0.0;
    std::size_t samples = 0;

    for (auto _ : state)
    {
        std::size_t live = 0;
        std::size_t event = 0;
        for (const AllocationOp& op : trace.ops)
        {
            if (op.kind == AllocationOp::Kind::Allocate)
            {
                if (ops.Allocate(op.slot, op.size))
                {
                    liveSize[op.slot] = op.size;
                    live += op.size;
                }
                else
                {
                    ++failures; // 入らなかった。実際のゲームなら、何かをあきらめる
                }
            }
            else
            {
                ops.Deallocate(op.slot);
                live -= liveSize[op.slot];
                liveSize[op.slot] = 0;
            }
            ops.Tick(event);

            if (++event % kProbeInterval == 0)
            {
                state.PauseTiming();
                const std::size_t largest = ops.LargestAllocatable();
                largestSum += static_cast<double>(largest);
                largestMin = std::min(largestMin, largest);
                // 外部断片化：空いているはずの量（容量 − 生きているバイト数）のうち、1 つの塊として使えない割合
                const double freeBytes = static_cast<double>(kCapacity - live);
                fragmentationSum += 1.0 - std::min(1.0, static_cast<double>(largest) / freeBytes);
                ++samples;
                if (csv != nullptr)
                {
                    std::fprintf(csv, "%s,%zu,%.3f,%.3f\n", name, event, static_cast<double>(largest) / (1 << 20),
                                 static_cast<double>(live) / (1 << 20));
                }
                state.ResumeTiming();
            }
        }
    }
    if (csv != nullptr)
    {
        std::fclose(csv);
    }

    const double n = samples == 0 ? 1.0 : static_cast<double>(samples);
    state.counters["failures"] = static_cast<double>(failures);
    state.counters["largest_avg_MB"] = largestSum / n / (1 << 20);
    state.counters["largest_min_MB"] = static_cast<double>(largestMin) / (1 << 20);
    state.counters["frag_avg"] = fragmentationSum / n;
    state.counters["peak_live_MB"] = static_cast<double>(trace.peakLiveBytes) / (1 << 20);
    state.counters["full_defrags"] = static_cast<double>(ops.FullDefrags());
}

// 同じ容量のバッファを用意する（calloc は 0 で埋めるので、ページに触れる）。
// static な std::vector<std::byte>(kCapacity) や std::make_unique<std::byte[]>(kCapacity) と書くと、
// C++20/23 ではどちらも constexpr なので、MSVC はコンパイル時の定数初期化を試みて 32MB の配列を評価し、
// コンパイラのヒープを使い果たす（C1060）。constexpr でない calloc で、実行時に確保する
std::byte* Buffer()
{
    static std::byte* buffer = static_cast<std::byte*>(std::calloc(kCapacity, 1)); // プロセスの終わりまで使う
    return buffer;
}

template <gmem::FitPolicy Policy>
void BM_LongRun_FreeList(benchmark::State& state, const char* name)
{
    gmem::FreeListAllocator heap(Buffer(), kCapacity, Policy);
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, name);
}

void BM_LongRun_FirstFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::FirstFit>(state, "FirstFit");
}

void BM_LongRun_NextFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::NextFit>(state, "NextFit");
}

void BM_LongRun_BestFit(benchmark::State& state)
{
    BM_LongRun_FreeList<gmem::FitPolicy::BestFit>(state, "BestFit");
}

void BM_LongRun_Tlsf(benchmark::State& state)
{
    gmem::TlsfAllocator heap(Buffer(), kCapacity);
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "TLSF");
}

void BM_LongRun_Buddy(benchmark::State& state)
{
    std::vector<std::byte> metadata(gmem::BuddyAllocator::MetadataSize(kCapacity, 64));
    gmem::BuddyHeap heap(Buffer(), kCapacity, 64, metadata.data(), metadata.size());
    PointerHeapOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "Buddy");
}

void BM_LongRun_SizeClass(benchmark::State& state)
{
    // 小さな確保のスラブに 8MB、大きな確保の TLSF に 24MB（合計は同じ 32MB）
    gmem::MemoryArena arena;
    (void)arena.Initialize({.reserveSize = 64_MiB});
    auto* small = *arena.CreateRegion({.name = "Small", .size = 8_MiB, .prefault = true});
    auto* large = *arena.CreateRegion({.name = "Large", .size = 24_MiB, .prefault = true});
    std::optional<gmem::SizeClassAllocator> heap;
    heap.emplace(*small, *large);
    PointerHeapOps ops(*heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "SizeClass");
}

void BM_LongRun_Relocatable(benchmark::State& state)
{
    // ハンドルの表もバッファの中に置くので、ヒープとして使える量は少し減る
    gmem::RelocatableHeap heap(Buffer(), kCapacity, GetLongRunTrace().slotCount);
    RelocatableOps ops(heap, GetLongRunTrace().slotCount);
    RunLongRun(state, ops, "Relocatable");
}

} // namespace

BENCHMARK(BM_LongRun_FirstFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_NextFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_BestFit)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Tlsf)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Buddy)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_SizeClass)->Unit(benchmark::kMillisecond)->Iterations(1);
BENCHMARK(BM_LongRun_Relocatable)->Unit(benchmark::kMillisecond)->Iterations(1);
