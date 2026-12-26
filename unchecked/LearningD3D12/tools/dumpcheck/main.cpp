// DirectX Dump Filesの確認用プログラム
//   dumpcheck.exe                        対応状況を表示するだけ（GPUに仕事を送らない）
//   dumpcheck.exe --tdr                  確認の入力後にTDRを1回起こす
//   dumpcheck.exe --tdr --overhead=high  負荷設定を変えてTDRを起こす（no / medium / high）
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <print>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

using Microsoft::WRL::ComPtr;

// Agility SDKのD3D12Core.dllを読み込ませるための公開シンボル
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

namespace
{
std::string ToUtf8(std::wstring_view text)
{
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
    return result;
}

void Check(HRESULT hr, std::source_location where = std::source_location::current())
{
    if (SUCCEEDED(hr)) return;
    std::println("失敗: {}({}) HRESULT=0x{:08X}", where.file_name(), where.line(), static_cast<unsigned>(hr));
    std::fflush(stdout);
    std::exit(1);
}

const char* YesNo(BOOL value) { return value ? "はい" : "いいえ"; }

std::filesystem::path ModulePath(HMODULE module)
{
    wchar_t buffer[32768]{};
    GetModuleFileNameW(module, buffer, static_cast<DWORD>(std::size(buffer)));
    return buffer;
}

void PrintWindowsVersion()
{
    constexpr const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    wchar_t display[64]{};
    wchar_t build[64]{};
    DWORD revision = 0;
    DWORD size = sizeof(display);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, display, &size);
    size = sizeof(build);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"CurrentBuild", RRF_RT_REG_SZ, nullptr, build, &size);
    size = sizeof(revision);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"UBR", RRF_RT_REG_DWORD, nullptr, &revision, &size);
    std::println("Windows              : {} ({}.{})", ToUtf8(display), ToUtf8(build), revision);
}

std::atomic<unsigned> gDebugMessages = 0;

void CALLBACK OnDebugMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
                             D3D12_MESSAGE_ID id, LPCSTR description, void*)
{
    if (severity > D3D12_MESSAGE_SEVERITY_WARNING) return; // 値が小さいほど重大
    ++gDebugMessages;
    std::println("[デバッグレイヤー] ID={} {}", static_cast<int>(id), description);
}

// ダンプのコールバックには引数でデバイスを渡せないので、所有しないポインターを置く。
// コールバック内ではAddRefとReleaseを呼ばない（仕様の制約）。
ID3D12DeviceDumpFile* gDumpDevice = nullptr;
HANDLE gDumpFinished = nullptr;
std::wstring gDumpPath;
std::atomic<HRESULT> gBlobResult = E_PENDING;

UINT OnDumpBegin(UINT64)
{
    static char note[] = "dumpcheck: intentional infinite loop in hang.hlsl";
    constexpr UINT64 noteId = 1; // アプリが決める識別子
    gBlobResult = gDumpDevice->AddBlobToDumpFile(note, sizeof(note), noteId);
    return 1; // 1ならダンプを作る
}

void OnDumpEnd(const wchar_t* path)
{
    if (path) gDumpPath = path;
    SetEvent(gDumpFinished);
}

std::vector<char> ReadShader(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool ConfirmTdr()
{
    std::println("");
    std::println("警告: これからGPUを意図的に停止させ、TDRを起こします。");
    std::println("  - 画面が数秒止まるか、暗転します。");
    std::println("  - GPUを使う他のアプリが終了し、保存していないデータを失うことがあります。");
    std::println("  - 作業中のデータを保存し、他のアプリを閉じてください。");
    std::print("続けるには TDR と入力してEnterを押してください: ");
    std::fflush(stdout);
    std::string answer;
    std::getline(std::cin, answer);
    return answer == "TDR";
}

int CauseTdr(ID3D12Device* device, D3D12_DUMP_FILE_DRIVER_OPTIONS options)
{
    const auto shader = ReadShader(ModulePath(nullptr).parent_path() / "hang.dxil");
    if (shader.empty())
    {
        std::println("hang.dxilを読み込めません。");
        return 1;
    }

    // ダンプの設定は、最初のキューを作る前に済ませる。
    ComPtr<ID3D12DeviceDumpFile> dumpDevice;
    Check(device->QueryInterface(IID_PPV_ARGS(&dumpDevice)));
    gDumpFinished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!gDumpFinished) Check(HRESULT_FROM_WIN32(GetLastError()));
    gDumpDevice = dumpDevice.Get();
    const HRESULT configured = dumpDevice->ConfigureDumpFile(options);
    std::println("ConfigureDumpFile    : 0x{:08X}", static_cast<unsigned>(configured));
    dumpDevice->SetDumpFileCallbacks(OnDumpBegin, OnDumpEnd);
    dumpDevice->RetainDumpFile(TRUE); // 既定では処理後に削除される

    ComPtr<ID3D12RootSignature> rootSignature;
    Check(device->CreateRootSignature(0, shader.data(), shader.size(), IID_PPV_ARGS(&rootSignature)));
    Check(rootSignature->SetName(L"Hang Root Signature"));

    D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = rootSignature.Get();
    psoDesc.CS = {shader.data(), shader.size()};
    ComPtr<ID3D12PipelineState> pso;
    Check(device->CreateComputePipelineState(&psoDesc, IID_PPV_ARGS(&pso)));
    Check(pso->SetName(L"Hang PSO"));

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufferDesc.Width = 256;
    bufferDesc.Height = 1;
    bufferDesc.DepthOrArraySize = 1;
    bufferDesc.MipLevels = 1;
    bufferDesc.SampleDesc.Count = 1;
    bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    bufferDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> buffer; // コミット済みリソースは0で初期化される
    Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
                                          D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&buffer)));
    Check(buffer->SetName(L"Hang State Buffer"));

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    Check(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)));
    Check(queue->SetName(L"Main Queue"));

    ComPtr<ID3D12CommandAllocator> allocator;
    Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    Check(allocator->SetName(L"Main Allocator"));
    ComPtr<ID3D12GraphicsCommandList> list;
    Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pso.Get(), IID_PPV_ARGS(&list)));
    Check(list->SetName(L"Hang Command List"));
    list->SetComputeRootSignature(rootSignature.Get());
    list->SetComputeRootUnorderedAccessView(0, buffer->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    Check(list->Close());

    ComPtr<ID3D12Fence> fence;
    Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    Check(fence->SetName(L"Main Fence"));
    HANDLE fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fenceEvent) Check(HRESULT_FROM_WIN32(GetLastError()));

    std::println("終わらないシェーダーを実行します...");
    std::fflush(stdout);
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    const HRESULT signaled = queue->Signal(fence.Get(), 1);
    // デバイスが失われると、フェンスはUINT64_MAXになり待機が解ける。
    if (SUCCEEDED(signaled) && SUCCEEDED(fence->SetEventOnCompletion(1, fenceEvent)))
    {
        if (WaitForSingleObject(fenceEvent, 60'000) == WAIT_TIMEOUT) std::println("60秒待ってもデバイスは失われませんでした。");
    }

    const HRESULT reason = device->GetDeviceRemovedReason();
    std::println("デバイス削除の理由   : 0x{:08X}", static_cast<unsigned>(reason));
    std::println("ダンプの完了を最大60秒待ちます...");
    std::fflush(stdout);
    const bool finished = WaitForSingleObject(gDumpFinished, 60'000) == WAIT_OBJECT_0;
    std::println("エラーコード         : {} (7=ハング, 9=ページフォルト)", static_cast<unsigned>(dumpDevice->GetDeviceErrorCode()));
    std::println("独自情報の追加       : 0x{:08X}", static_cast<unsigned>(gBlobResult.load()));
    if (!finished)
    {
        std::println("結果                 : 終了コールバックが呼ばれませんでした。");
        return 1;
    }
    std::error_code error;
    const auto size = std::filesystem::file_size(gDumpPath, error);
    std::println("ダンプ               : {}", ToUtf8(gDumpPath));
    if (error)
    {
        std::println("結果                 : ファイルを確認できません。{}", error.value());
        return 1;
    }
    std::println("サイズ               : {} バイト", size);
    std::println("結果                 : .dxdmpが生成されました。PIXで開いてください。");
    return 0;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);

    bool tdr = false;
    auto options = D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring_view arg = argv[i];
        if (arg == L"--tdr") tdr = true;
        else if (arg == L"--overhead=no") options = D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD;
        else if (arg == L"--overhead=medium") options = D3D12_DUMP_FILE_DRIVER_OPTION_MEDIUM_OVERHEAD;
        else if (arg == L"--overhead=high") options = D3D12_DUMP_FILE_DRIVER_OPTION_HIGH_OVERHEAD;
        else
        {
            std::println("使い方: dumpcheck.exe [--tdr] [--overhead=no|medium|high]");
            return 2;
        }
    }

    ComPtr<ID3D12Debug> debug;
    Check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    debug->EnableDebugLayer();
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred;
    Check(D3D12GetDebugInterface(IID_PPV_ARGS(&dred)));
    dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);

    ComPtr<IDXGIFactory6> factory;
    Check(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
    DXGI_ADAPTER_DESC1 adapterDesc{};
    Check(adapter->GetDesc1(&adapterDesc));
    LARGE_INTEGER driver{};
    Check(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver));

    ComPtr<ID3D12Device> device;
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)));
    Check(device->SetName(L"Main Device"));
    ComPtr<ID3D12Device16> device16; // CheckFeatureSupport1のため
    Check(device.As(&device16));
    ComPtr<ID3D12InfoQueue1> infoQueue;
    DWORD cookie = 0;
    Check(device.As(&infoQueue));
    Check(infoQueue->RegisterMessageCallback(OnDebugMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie));

    PrintWindowsVersion();
    std::println("GPU                  : {}", ToUtf8(adapterDesc.Description));
    std::println("ドライバー(WDDM表記) : {}.{}.{}.{}", HIWORD(driver.HighPart), LOWORD(driver.HighPart),
                 HIWORD(driver.LowPart), LOWORD(driver.LowPart));
    std::println("D3D12Core.dll        : {}", ToUtf8(ModulePath(GetModuleHandleW(L"D3D12Core.dll")).wstring()));

    std::println("\n[DirectX Dump Files]");
    D3D12_FEATURE_DATA_DUMP_FILE dump{};
    const HRESULT dumpResult = device16->CheckFeatureSupport1(D3D12_FEATURE_DUMP_FILE, &dump, sizeof(dump), D3D12_SDK_VERSION);
    std::println("CheckFeatureSupport1 : 0x{:08X}", static_cast<unsigned>(dumpResult));
    if (SUCCEEDED(dumpResult))
    {
        const auto has = [&](UINT bit) { return YesNo((dump.DumpFileDriverOptionsMask & bit) != 0); };
        std::println("OSの対応             : {}", YesNo(dump.SupportedByOS));
        std::println("ドライバーの階層     : {} (0=非対応)", static_cast<int>(dump.DumpFileDriverTier));
        std::println("対応オプション       : 0x{:X}", dump.DumpFileDriverOptionsMask);
        std::println("  NO_OVERHEAD        : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD));
        std::println("  MEDIUM_OVERHEAD    : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_MEDIUM_OVERHEAD));
        std::println("  HIGH_OVERHEAD      : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_HIGH_OVERHEAD));
        std::println("  SHADER_REGISTERS   : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_SHADER_REGISTERS));
        std::println("  RESOURCES          : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_RESOURCES));
        std::println("  EVENT_MARKERS      : {}", has(D3D12_DUMP_FILE_DRIVER_OPTION_EVENT_MARKERS));
    }

    std::println("\n[関連機能]");
    D3D12_FEATURE_DATA_DEBUG_BREAK debugBreak{};
    const HRESULT breakResult = device16->CheckFeatureSupport1(D3D12_FEATURE_DEBUG_BREAK, &debugBreak, sizeof(debugBreak), D3D12_SDK_VERSION);
    if (SUCCEEDED(breakResult)) std::println("DebugBreak()の停止   : {}", YesNo(debugBreak.HaltSupported));
    else std::println("DebugBreak()         : 取得できません 0x{:08X}", static_cast<unsigned>(breakResult));
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options12{};
    Check(device16->CheckFeatureSupport1(D3D12_FEATURE_D3D12_OPTIONS12, &options12, sizeof(options12), D3D12_SDK_VERSION));
    std::println("Enhanced Barriers    : {}", YesNo(options12.EnhancedBarriersSupported));
    std::println("\nデバッグレイヤーの警告以上: {}件", gDebugMessages.load());
    std::fflush(stdout);

    if (!tdr) return 0;
    if (!ConfirmTdr())
    {
        std::println("中止しました。TDRは起こしていません。");
        return 0;
    }
    return CauseTdr(device.Get(), options);
}
