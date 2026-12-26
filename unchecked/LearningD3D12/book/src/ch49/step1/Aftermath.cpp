#include "Aftermath.h"

#include "CrashContext.h"
#include "Files.h"
#include "Log.h"
#include "Text.h"

#ifdef USE_AFTERMATH

#include <GFSDK_Aftermath.h>
#include <GFSDK_Aftermath_GpuCrashDump.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace
{
std::atomic<bool> running = false;
std::string executableId;
std::mutex contextMutex; // 複数のスレッドが、同時に記録する（第30章）
std::map<ID3D12GraphicsCommandList*, GFSDK_Aftermath_ContextHandle> contexts;

// 次の2つは、Aftermathのスレッドから呼ばれる。例外を外へ出してはいけない。
void GFSDK_AFTERMATH_CALL OnDump(const void* data, const uint32_t size, void*)
{
    try
    {
        const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        const std::filesystem::path path = UserDataFolder() / std::format("aftermath-{:%Y%m%d-%H%M%S}.nv-gpudmp", now);
        std::ofstream(path, std::ios::binary).write(static_cast<const char*>(data), size);
        Log("Aftermath     : {}", ToUtf8(path.native()));
    }
    catch (...)
    {
        WriteLog("Aftermath     : 保存できませんでした");
    }
}

void GFSDK_AFTERMATH_CALL OnDescription(PFN_GFSDK_Aftermath_AddGpuCrashDumpDescription add, void*)
{
    try
    {
        add(GFSDK_Aftermath_GpuCrashDumpDescriptionKey_ApplicationName, "LearningD3D12 Renderer");
        const std::string context = DescribeContext(LatestCrashContext(), executableId);
        add(GFSDK_Aftermath_GpuCrashDumpDescriptionKey_UserDefined, context.c_str());
    }
    catch (...)
    {
        // 説明がなくても、記録は作られる。
    }
}

bool Succeeded(GFSDK_Aftermath_Result result, const char* api)
{
    if (GFSDK_Aftermath_SUCCEED(result))
    {
        return true;
    }
    Log("Aftermath     : {}が失敗しました (0x{:08X})", api, static_cast<unsigned>(result));
    return false;
}
} // namespace

void EnableAftermath()
{
    executableId = ExecutableId();
    running = Succeeded(GFSDK_Aftermath_EnableGpuCrashDumps(
                            GFSDK_Aftermath_Version_API, GFSDK_Aftermath_GpuCrashDumpWatchedApiFlags_DX,
                            GFSDK_Aftermath_GpuCrashDumpFeatureFlags_Default, OnDump, nullptr, OnDescription, nullptr, nullptr),
                        "EnableGpuCrashDumps");
}

bool StartAftermath(ID3D12Device* device)
{
    if (!running)
    {
        return false;
    }
    // 見つける誤りを増やすEnableShaderErrorReportingは、付けない。今まで動いていた物も止まるようになる。
    constexpr uint32_t flags = GFSDK_Aftermath_FeatureFlags_EnableMarkers |
                               GFSDK_Aftermath_FeatureFlags_EnableResourceTracking |
                               GFSDK_Aftermath_FeatureFlags_GenerateShaderDebugInfo;
    running = Succeeded(GFSDK_Aftermath_DX12_Initialize(GFSDK_Aftermath_Version_API, flags, device), "DX12_Initialize");
    if (running)
    {
        Log("Aftermath     : 有効。DirectX Dump Filesは使いません");
    }
    return running;
}

void MarkForAftermath(ID3D12GraphicsCommandList* list, std::string_view text)
{
    if (!running)
    {
        return;
    }
    GFSDK_Aftermath_ContextHandle context = nullptr;
    {
        const std::scoped_lock lock(contextMutex);
        const auto found = contexts.find(list);
        if (found != contexts.end())
        {
            context = found->second;
        }
        else if (GFSDK_Aftermath_SUCCEED(GFSDK_Aftermath_DX12_CreateContextHandle(list, &context)))
        {
            contexts.emplace(list, context); // リストを作り直さない限り、使い続けられる
        }
    }
    if (context)
    {
        // 文字は、ここで写される。
        GFSDK_Aftermath_SetEventMarker(context, text.data(), static_cast<uint32_t>(text.size()));
    }
}

void NameForAftermath(ID3D12Resource* resource)
{
    if (running)
    {
        GFSDK_Aftermath_DX12_UpdateResourceInfo(resource);
    }
}

void WaitForAftermath()
{
    using namespace std::chrono_literals;
    if (!running)
    {
        return;
    }
    // デバイスが失われたことは、Aftermathの処理より先に分かる。まだ始まっていないこともある。
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    GFSDK_Aftermath_CrashDump_Status status = GFSDK_Aftermath_CrashDump_Status_Unknown;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (!GFSDK_Aftermath_SUCCEED(GFSDK_Aftermath_GetCrashDumpStatus(&status)) ||
            status == GFSDK_Aftermath_CrashDump_Status_Finished ||
            status == GFSDK_Aftermath_CrashDump_Status_CollectingDataFailed)
        {
            break;
        }
        std::this_thread::sleep_for(50ms);
    }
    Log("Aftermath     : {}", status == GFSDK_Aftermath_CrashDump_Status_Finished ? "記録が完成" : "記録は作られませんでした");
}

#else

void EnableAftermath()
{
    Log("Aftermath     : SDKなしでビルドされています");
}

bool StartAftermath(ID3D12Device*)
{
    return false;
}
void MarkForAftermath(ID3D12GraphicsCommandList*, std::string_view) {}
void NameForAftermath(ID3D12Resource*) {}
void WaitForAftermath() {}

#endif
