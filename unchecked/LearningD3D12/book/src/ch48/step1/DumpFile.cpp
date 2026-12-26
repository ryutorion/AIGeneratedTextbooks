#include "DumpFile.h"

#include "CrashContext.h"
#include "CrashOutbox.h"
#include "Error.h"
#include "Files.h"
#include "Log.h"
#include "PrivateText.h"
#include "Text.h"

#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <semaphore>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// コールバックは引数でデバイスを受け取れない。参照を増減させてもいけないので、所有しないポインターを置く。
ID3D12DeviceDumpFile* dumpDevice = nullptr;
std::atomic<bool> dumpStarted = false;
std::binary_semaphore dumpFinished{0};
constexpr std::size_t KeptCrashes = 5;

std::wstring finishedPath; // dumpFinishedを放す前に書き、受け取ってから読む
std::vector<PrivateWord> privateWords;
std::string executableId; // コールバックの中で調べずに済むよう、先に求めておく

// ダンプに入れる、アプリ独自の情報の種類。解析する側と、番号を合わせる。
enum class BlobKind : UINT64
{
    Context = 1, // 状態。JSON
    Log = 2,     // 最近のログ。UTF-8
};

void AddText(BlobKind kind, std::string text)
{
    // 中身は、呼び出しの間に写される。合計2MBまで。
    const HRESULT hr = dumpDevice->AddBlobToDumpFile(text.data(), static_cast<UINT>(text.size()), static_cast<UINT64>(kind));
    if (FAILED(hr))
    {
        Log("ダンプ        : 独自の情報を入れられません (0x{:08X})", static_cast<unsigned>(hr));
    }
}

// 次の2つは、ランタイムがダンプを作るときに呼ぶ。
UINT OnDumpBegin(UINT64)
{
    dumpStarted = true;
    WriteLog("ダンプ        : 作成を開始");
    try
    {
        AddText(BlobKind::Context, DescribeContext(LatestCrashContext(), executableId));
        AddText(BlobKind::Log, HidePrivateText(RecentLog(), privateWords));
    }
    catch (...)
    {
        // 独自の情報を入れられなくても、ダンプは作る。ここから例外を出してはいけない。
    }
    return 1; // 1なら作る。0ならやめる
}

void OnDumpEnd(const wchar_t* path)
{
    finishedPath = path ? path : L"";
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
    executableId = ExecutableId();
    privateWords = FindPrivateWords();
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
        return;
    }
    if (finishedPath.empty())
    {
        return;
    }
    try
    {
        const std::filesystem::path folder = KeepCrashFiles(UserDataFolder() / L"Outbox", finishedPath,
                                                            HidePrivateText(RecentLog(), privateWords), KeptCrashes);
        Log("控え          : {}", ToUtf8(folder.native()));
    }
    catch (const std::exception& error)
    {
        Log("控えを作れません: {}", error.what()); // 元のダンプは残っている
    }
}
