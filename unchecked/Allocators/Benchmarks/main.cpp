#include "gmem/Config.h"

#include <benchmark/benchmark.h>

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr const char* BuildConfigName()
{
#if GMEM_CONFIG_RELEASE
    return "Release";
#elif GMEM_CONFIG_PROFILE
    return "Profile";
#else
    return "Debug";
#endif
}

// 性能の高いコア（P コア）だけでプロセスを動かす。
// P コアと E コアが混在する CPU では、スレッドがどちらで動くかで速さが 2〜3 倍変わり、
// ベンチマークの値が実行ごとに大きくばらつく。性能の高いコアの集合に固定して、ばらつきを抑える。
// 戻り値は、使うコアの説明（結果のコンテキストに記録する）。
std::string PinToPerformanceCores()
{
    ULONG length = 0;
    ::GetSystemCpuSetInformation(nullptr, 0, &length, ::GetCurrentProcess(), 0);
    std::vector<std::byte> buffer(length);
    auto* first = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(buffer.data());
    if (!::GetSystemCpuSetInformation(first, length, &length, ::GetCurrentProcess(), 0))
    {
        return "all (GetSystemCpuSetInformation failed)";
    }

    // EfficiencyClass が大きいほど性能の高いコア
    BYTE maxClass = 0;
    BYTE minClass = 0xFF;
    for (ULONG offset = 0; offset < length;)
    {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Type == CpuSetInformation)
        {
            maxClass = std::max(maxClass, info->CpuSet.EfficiencyClass);
            minClass = std::min(minClass, info->CpuSet.EfficiencyClass);
        }
        offset += info->Size;
    }
    if (maxClass == minClass)
    {
        return "all (homogeneous)"; // すべてのコアが同じ種類なら何もしない
    }

    std::vector<ULONG> ids;
    for (ULONG offset = 0; offset < length;)
    {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Type == CpuSetInformation && info->CpuSet.EfficiencyClass == maxClass)
        {
            ids.push_back(info->CpuSet.Id);
        }
        offset += info->Size;
    }
    if (!::SetProcessDefaultCpuSets(::GetCurrentProcess(), ids.data(), static_cast<ULONG>(ids.size())))
    {
        return "all (SetProcessDefaultCpuSets failed)";
    }
    // メインスレッドはすでに動いているので、スレッドにも同じ設定をする
    ::SetThreadSelectedCpuSets(::GetCurrentThread(), ids.data(), static_cast<ULONG>(ids.size()));
    return "performance cores (" + std::to_string(ids.size()) + " logical processors)";
}

} // namespace

int main(int argc, char** argv)
{
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv))
    {
        return 1;
    }

    // 結果の先頭（コンテキスト）にビルド構成と使ったコアを記録する。JSON で保存したときにも残る
    benchmark::AddCustomContext("gmem_config", BuildConfigName());
    benchmark::AddCustomContext("gmem_cpu_sets", PinToPerformanceCores());

#if !GMEM_CONFIG_RELEASE
    std::fprintf(stderr, "警告: %s 構成で実行しています。ベンチマークは Release 構成で測ってください。\n",
                 BuildConfigName());
#endif

    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
