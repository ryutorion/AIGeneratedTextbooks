#include "DebugLayer.h"

#include "Error.h"
#include "Log.h"

#include <atomic>

#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
// コールバックは別のスレッドから呼ばれることがある。
std::atomic<unsigned> messageCount = 0;

const char* SeverityName(D3D12_MESSAGE_SEVERITY severity)
{
    switch (severity)
    {
    case D3D12_MESSAGE_SEVERITY_CORRUPTION:
        return "破損";
    case D3D12_MESSAGE_SEVERITY_ERROR:
        return "エラー";
    case D3D12_MESSAGE_SEVERITY_WARNING:
        return "警告";
    default:
        return "情報";
    }
}

// この中からD3D12のAPIを呼んではいけない。
void CALLBACK OnMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id,
                        const char* description, void*) noexcept
{
    // 値が小さいほど重大。INFOは、オブジェクトの作成のたびに届くので省く。
    if (severity > D3D12_MESSAGE_SEVERITY_WARNING)
    {
        return;
    }
    // 「古いAPIを使っている」という提案。DirectStorageの中から出るので、こちらでは直せない。
    if (id == D3D12_MESSAGE_ID_DEPRECATED_API)
    {
        return;
    }
    // 「バッファーの初期状態の指定は無視した」という知らせ。GACLを使う要求ごとに、DirectStorageの中から出る。
    if (id == D3D12_MESSAGE_ID_CREATERESOURCE_STATE_IGNORED)
    {
        return;
    }
    // 「ライブラリに、その名前のPSOがない」という知らせ。最初の起動では当たり前で、PipelineLibraryが作って加える。
    if (id == D3D12_MESSAGE_ID_LOADPIPELINE_NAMENOTFOUND)
    {
        return;
    }
    ++messageCount;
    Log("[D3D12 {} ID={}] {}", SeverityName(severity), static_cast<int>(id), description);
}
} // namespace

void EnableDebugLayer()
{
    ComPtr<ID3D12Debug> debug;
    ThrowIfFailed(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "D3D12GetDebugInterface");
    debug->EnableDebugLayer();
    if constexpr (UseGpuValidation)
    {
        ComPtr<ID3D12Debug1> debug1;
        ThrowIfFailed(debug.As(&debug1), "QueryInterface(ID3D12Debug1)");
        debug1->SetEnableGPUBasedValidation(TRUE);
    }
}

DWORD StartDebugMessages(ID3D12Device* device)
{
    ComPtr<ID3D12InfoQueue1> queue;
    ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&queue)), "QueryInterface(ID3D12InfoQueue1)");
    DWORD cookie = 0;
    ThrowIfFailed(queue->RegisterMessageCallback(OnMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie),
                  "RegisterMessageCallback");

    // デバッガーの下では、エラーを出した呼び出しの中で止める。
    if (IsDebuggerPresent())
    {
        ThrowIfFailed(queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE), "SetBreakOnSeverity");
        ThrowIfFailed(queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE), "SetBreakOnSeverity");
    }
    return cookie;
}

void FinishDebugLayer(ID3D12DebugDevice* last, DWORD cookie)
{
    // 参照の数を調べるには、1つ増やして戻す。1なら、残っているのはlastだけ。
    last->AddRef();
    if (last->Release() > 1)
    {
        last->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
    }

    // 解除しないと、プロセスの終了処理の途中でも呼ばれることがある。
    ComPtr<ID3D12InfoQueue1> queue;
    if (SUCCEEDED(last->QueryInterface(IID_PPV_ARGS(&queue))))
    {
        queue->UnregisterMessageCallback(cookie);
    }
    Log("デバッグ警告  : {}件", messageCount.load());
}
