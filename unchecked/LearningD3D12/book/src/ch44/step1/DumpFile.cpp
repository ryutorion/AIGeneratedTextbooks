#include "DumpFile.h"

#include "Error.h"
#include "Log.h"
#include "Text.h"

#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <semaphore>

using Microsoft::WRL::ComPtr;

namespace
{
// コールバックは引数でデバイスを受け取れない。参照を増減させてもいけないので、所有しないポインターを置く。
ID3D12DeviceDumpFile* dumpDevice = nullptr;
std::atomic<bool> dumpStarted = false;
std::binary_semaphore dumpFinished{0};

// 次の2つは、ランタイムがダンプを作るときに呼ぶ。
UINT OnDumpBegin(UINT64)
{
    dumpStarted = true;
    WriteLog("ダンプ        : 作成を開始");
    return 1; // 1なら作る。0ならやめる
}

void OnDumpEnd(const wchar_t* path)
{
    Log("ダンプ        : {}", path ? ToUtf8(path) : "(パスなし)");
    dumpFinished.release();
}

const char* ErrorCodeName(D3D12_DEVICE_ERROR_CODE code)
{
    switch (code)
    {
    case D3D12_DEVICE_ERROR_NONE:
        return "なし";
    case D3D12_DEVICE_ERROR_DEVICE_HUNG:
        return "ハング";
    case D3D12_DEVICE_ERROR_PAGE_FAULT:
        return "ページフォルト";
    default:
        return "不明";
    }
}

// 目印を、ドライバーにも伝える。この後に作るコマンドリストから効く。
void SendMarkersToDriver(ID3D12Device* device)
{
    D3D12_FEATURE_DATA_USER_DEFINED_ANNOTATION annotation{};
    ThrowIfFailed(device->CheckFeatureSupport(D3D12_FEATURE_USER_DEFINED_ANNOTATION, &annotation, sizeof(annotation)),
                  "CheckFeatureSupport(D3D12_FEATURE_USER_DEFINED_ANNOTATION)");
    if (!annotation.Supported)
    {
        Log("ダンプの目印  : ドライバーが非対応");
        return;
    }
    ComPtr<ID3D12DeviceTools2> tools;
    ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&tools)), "QueryInterface(ID3D12DeviceTools2)");
    ThrowIfFailed(tools->SetUserDefinedAnnotationMode(D3D12_USER_DEFINED_ANNOTATION_MODE_DRIVER_RETAIL),
                  "SetUserDefinedAnnotationMode");
    Log("ダンプの目印  : ドライバーにも伝える");
}
} // namespace

void StartDumpFile(ID3D12Device* device, const D3D12_FEATURE_DATA_DUMP_FILE& support, const DumpOptions& options)
{
    if (!support.SupportedByOS)
    {
        Log("ダンプ        : 使えません。Windowsの更新が必要です");
        return;
    }
    ComPtr<ID3D12DeviceDumpFile> dump;
    ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&dump)), "QueryInterface(ID3D12DeviceDumpFile)");
    const D3D12_DUMP_FILE_DRIVER_OPTIONS supported = SupportedOptions(options.driver, support.DumpFileDriverOptionsMask);
    if (supported != 0)
    {
        ThrowIfFailed(dump->ConfigureDumpFile(supported), "ConfigureDumpFile");
    }
    Log("ダンプの設定  : {}（希望 {}）", DescribeOptions(supported), DescribeOptions(options.driver));
    if (options.markers)
    {
        SendMarkersToDriver(device);
    }
    dump->RetainDumpFile(TRUE); // 既定では、終了のコールバックから戻ると消される
    dumpDevice = dump.Get();
    dump->SetDumpFileCallbacks(OnDumpBegin, OnDumpEnd);
}

void WaitForDump()
{
    using namespace std::chrono_literals;

    if (!dumpDevice)
    {
        return;
    }
    // プロセスが先に終わると、ダンプは完成しない。
    bool finished = dumpFinished.try_acquire_for(2s);
    if (!finished && (dumpStarted || dumpDevice->GetDeviceErrorCode() != D3D12_DEVICE_ERROR_NONE))
    {
        finished = dumpFinished.try_acquire_for(30s);
    }
    const D3D12_DEVICE_ERROR_CODE code = dumpDevice->GetDeviceErrorCode();
    Log("エラーコード  : {} ({})", ErrorCodeName(code), static_cast<unsigned>(code));
    if (!finished)
    {
        Log("ダンプ        : {}", dumpStarted ? "時間内に完成しませんでした" : "作られませんでした");
    }
}
