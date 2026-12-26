#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <span>

// GPUへ仕事を送る列と、どこまで終わったかを知るフェンス。1つのスレッドから使う。
class CommandQueue
{
public:
    CommandQueue(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name);
    ~CommandQueue();

    CommandQueue(const CommandQueue&) = delete;
    CommandQueue& operator=(const CommandQueue&) = delete;

    // 記録を終えたコマンドリストを、並んだ順に送り、印を付ける。GPUの完了は待たない。
    UINT64 Execute(std::span<ID3D12CommandList* const> lists);
    UINT64 Execute(ID3D12CommandList* list) { return Execute(std::span(&list, 1)); }

    // ここまでに送った仕事の後ろに印を付ける。戻り値は、その印の番号。
    UINT64 Signal();

    // 印の番号まで終わったかを、待たずに調べる。
    bool IsComplete(UINT64 value) const { return fence_->GetCompletedValue() >= value; }

    // 印の番号まで終わるのを、CPUを眠らせて待つ。
    void Wait(UINT64 value) const;

    // この後に送る仕事を、otherの印の番号まで終わるのを待ってから始めさせる。待つのはGPUで、CPUは待たない。
    void WaitFor(const CommandQueue& other, UINT64 value) const;

    // 送った仕事がすべて終わるのを待つ。後片付けで使うので、失敗しても例外を投げない。
    void WaitIdle() noexcept;

    ID3D12CommandQueue* Get() const { return queue_.Get(); }
    ID3D12Fence* Fence() const { return fence_.Get(); } // 印の番号を数える物。ほかのキューを待たせるときに使う

private:
    const Device& device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    UINT64 lastSignaled_ = 0;
};
