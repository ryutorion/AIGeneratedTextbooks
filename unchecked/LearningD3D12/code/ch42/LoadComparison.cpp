#include "LoadComparison.h"

#include "BusyLoad.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Error.h"
#include "LoadMethod.h"
#include "Log.h"
#include "Statistics.h"
#include "StreamingTexture.h"
#include "TextureFile.h"
#include "TilePool.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
constexpr int PictureCount = 48;

double Milliseconds(Clock::duration duration)
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

// このプロセスの全スレッドが、CPUを使ったサイクル数。OSの時計の刻み（約16ミリ秒）より細かく測れる。
std::uint64_t ProcessCycles()
{
    ULONG64 cycles = 0;
    if (!QueryProcessCycleTime(GetCurrentProcess(), &cycles))
    {
        ThrowLastError("QueryProcessCycleTime");
    }
    return cycles;
}

// サイクル数をミリ秒に直すため、時計の速さを測る。
double CyclesPerMillisecond()
{
    const Clock::time_point start = Clock::now();
    const std::uint64_t first = __rdtsc();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    return static_cast<double>(__rdtsc() - first) / Milliseconds(Clock::now() - start);
}

// 短い間だけ眠るタイマー。待つ間のCPU時間を、測る値に混ぜないために使う。
class ShortSleep
{
public:
    ShortSleep()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS))
    {
        if (!timer_)
        {
            ThrowLastError("CreateWaitableTimerExW");
        }
    }
    ~ShortSleep() { CloseHandle(timer_); }
    ShortSleep(const ShortSleep&) = delete;
    ShortSleep& operator=(const ShortSleep&) = delete;

    void Sleep() const
    {
        LARGE_INTEGER time{.QuadPart = -2000}; // 100ナノ秒の2000倍で、0.2ミリ秒
        if (SetWaitableTimer(timer_, &time, 0, nullptr, nullptr, FALSE))
        {
            WaitForSingleObject(timer_, INFINITE);
        }
    }

private:
    HANDLE timer_;
};

// 書き込み先。すべての段にタイルをつないでおき、どの方法でも同じ物を使う。
class Destinations
{
public:
    explicit Destinations(const Device& device)
        : descriptors_(device), queue_(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Tile Queue")
    {
        for (int i = 0; i < PictureCount; ++i)
        {
            const TextureInfo info = TextureFile(PicturePath(i)).Info();
            const UINT baseMip = SplitTexture(info, TextureChunkSize).back().firstMip;
            baseMips_.push_back(baseMip);
            mipCounts_.push_back(info.mipCount);
            textures_.emplace_back(device, descriptors_, info, baseMip, L"Destination");
        }
        UINT tileCount = 0;
        for (std::size_t i = 0; i < textures_.size(); ++i)
        {
            for (UINT mip = 0; mip <= baseMips_[i]; ++mip)
            {
                tileCount += textures_[i].TileCount(mip);
            }
        }
        pool_.emplace(device, tileCount, L"Destination Tiles");
        for (std::size_t i = 0; i < textures_.size(); ++i)
        {
            for (UINT mip = 0; mip <= baseMips_[i]; ++mip)
            {
                textures_[i].Map(queue_, *pool_, mip, pool_->Allocate(textures_[i].TileCount(mip)).value());
            }
        }
        mapped_ = queue_.Signal();
        queue_.Wait(mapped_);
    }

    // onlySmallなら、まとめて圧縮した小さい段だけを読む。
    TextureLoader::Job MakeJob(std::size_t index, bool onlySmall) const
    {
        const UINT firstMip = onlySmall ? baseMips_[index] : 0;
        return {.index = index,
                .firstMip = firstMip,
                .mipCount = mipCounts_[index] - firstMip,
                .texture = textures_[index].Get(),
                .fence = queue_.Fence(),
                .fenceValue = mapped_};
    }

private:
    DescriptorHeap descriptors_;
    CommandQueue queue_;
    std::optional<TilePool> pool_; // texturesより後に壊れる
    std::deque<StreamingTexture> textures_;
    std::vector<UINT> baseMips_;
    std::vector<UINT> mipCounts_;
    UINT64 mapped_ = 0;
};

struct Measured
{
    double wall = 0.0; // ミリ秒
    double cpu = 0.0;  // 全スレッドの合計。ミリ秒
};

void WaitForCount(TextureLoader& loader, const ShortSleep& sleep, std::size_t count)
{
    for (std::size_t finished = 0; finished < count;)
    {
        const std::size_t taken = loader.TakeFinished().size();
        finished += taken;
        if (taken == 0)
        {
            sleep.Sleep();
        }
    }
}

// 48枚を一度に頼む。
Measured LoadTogether(TextureLoader& loader, const Destinations& destinations, const ShortSleep& sleep, bool onlySmall,
                      double cyclesPerMillisecond)
{
    const std::uint64_t cycles = ProcessCycles();
    const Clock::time_point start = Clock::now();
    for (std::size_t i = 0; i < PictureCount; ++i)
    {
        loader.Request(destinations.MakeJob(i, onlySmall));
    }
    loader.Submit();
    WaitForCount(loader, sleep, PictureCount);
    return {Milliseconds(Clock::now() - start),
            static_cast<double>(ProcessCycles() - cycles) / cyclesPerMillisecond};
}

// 小さい段を1枚ずつ、終わるのを見てから次を頼む。1枚あたりの時間を返す。
double LoadOneByOne(TextureLoader& loader, const Destinations& destinations)
{
    const Clock::time_point start = Clock::now();
    for (std::size_t i = 0; i < PictureCount; ++i)
    {
        loader.Request(destinations.MakeJob(i, true));
        loader.Submit();
        while (loader.TakeFinished().empty()) // 1ミリ秒より短い時間を測るので、眠らずに待つ
        {
            YieldProcessor();
        }
    }
    return Milliseconds(Clock::now() - start) / PictureCount;
}

// 1つの方法の、すべての条件の結果。
struct Samples
{
    std::string name;
    std::vector<double> create; // 係を作り、ファイルを開き、最初の1枚を読むまで
    std::vector<double> idle;
    std::vector<double> idleCpu;
    std::vector<double> tails;
    std::vector<double> single;
    std::vector<double> gpuBusy;
    std::vector<double> gpuSlowdown; // 読み込みの間、負荷の計算がどれだけ遅くなったか（%）
    std::vector<double> cpuBusy;
};

void WriteRow(const std::string& name, const std::vector<double>& values, const char* unit)
{
    const auto [median, smallest, largest] = Summarize(values);
    Log("  {:<24} {:8.2f} ({:.2f}〜{:.2f}) {}", name, median, smallest, largest, unit);
}
} // namespace

void CompareLoadMethods(const Device& device, std::size_t rounds)
{
    const double cyclesPerMillisecond = CyclesPerMillisecond();
    const ShortSleep sleep;
    const Destinations destinations(device);
    const std::span<const LoadMethod> methods = AllLoadMethods();
    std::vector<Samples> samples(methods.size());
    std::vector<std::size_t> order(methods.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::mt19937 random(38); // 毎回同じ並びにして、結果を比べられるようにする

    for (std::size_t round = 0; round < rounds; ++round)
    {
        std::ranges::shuffle(order, random); // 「先に測った方法が不利」のような偏りを、散らす
        for (const std::size_t index : order)
        {
            Samples& sample = samples[index];
            const Clock::time_point start = Clock::now();
            const std::unique_ptr<TextureLoader> loader = CreateTextureLoader(device, methods[index]);
            for (int i = 0; i < PictureCount; ++i)
            {
                loader->Add(PicturePath(i));
            }
            loader->Request(destinations.MakeJob(0, true)); // シェーダーの準備など、最初だけの仕事を済ませる
            loader->Submit();
            WaitForCount(*loader, sleep, 1);
            sample.create.push_back(Milliseconds(Clock::now() - start));
            sample.name = loader->Name();

            const Measured idle = LoadTogether(*loader, destinations, sleep, false, cyclesPerMillisecond);
            sample.idle.push_back(idle.wall);
            sample.idleCpu.push_back(idle.cpu);
            sample.tails.push_back(LoadTogether(*loader, destinations, sleep, true, cyclesPerMillisecond).wall);
            sample.single.push_back(LoadOneByOne(*loader, destinations));
            {
                const GpuLoad load(device);
                std::this_thread::sleep_for(std::chrono::milliseconds(100)); // GPUの周波数が上がるのを待つ
                const std::uint64_t before = load.Completed();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                const double normal = static_cast<double>(load.Completed() - before) / 100.0;
                const std::uint64_t first = load.Completed();
                const double wall = LoadTogether(*loader, destinations, sleep, false, cyclesPerMillisecond).wall;
                const double during = static_cast<double>(load.Completed() - first) / wall;
                sample.gpuBusy.push_back(wall);
                sample.gpuSlowdown.push_back((1.0 - during / normal) * 100.0);
            }
            {
                const CpuLoad load(std::thread::hardware_concurrency());
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                sample.cpuBusy.push_back(LoadTogether(*loader, destinations, sleep, false, cyclesPerMillisecond).wall);
            }
        }
        Log("比較          : {}/{}回目が終わりました", round + 1, rounds);
    }

    constexpr std::array rows{
        std::pair{"全部の段（48枚）", &Samples::idle},          std::pair{"  使ったCPU時間", &Samples::idleCpu},
        std::pair{"小さい段だけ（48枚）", &Samples::tails},     std::pair{"小さい段を1枚ずつ（1枚分）", &Samples::single},
        std::pair{"全部の段、GPUが忙しい", &Samples::gpuBusy},  std::pair{"  負荷の計算の遅れ", &Samples::gpuSlowdown},
        std::pair{"全部の段、CPUが忙しい", &Samples::cpuBusy}, std::pair{"準備と最初の1枚", &Samples::create},
    };
    for (const auto& [title, member] : rows)
    {
        Log("[{}] 中央値 (最小〜最大)", title);
        for (const Samples& sample : samples)
        {
            WriteRow(sample.name, sample.*member, member == &Samples::gpuSlowdown ? "%" : "ミリ秒");
        }
    }
}
