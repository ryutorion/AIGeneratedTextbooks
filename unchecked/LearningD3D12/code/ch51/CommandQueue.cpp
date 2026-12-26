#include "CommandQueue.h"

#include <stdexcept>
#include <string>

CommandQueue::CommandQueue(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name) : device_(device)
{
    const D3D12_COMMAND_QUEUE_DESC desc{
        .Type = type,
        .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
        .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
        .NodeMask = 0, // GPUは1つ
    };
    device_.Check(device_.Get()->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)), "CreateCommandQueue");
    device_.Check(queue_->SetName(name), "ID3D12CommandQueue::SetName");

    // 0から始める。最初の印は1なので、何も送らないうちは「印の0番まで終わっている」。
    device_.Check(device_.Get()->CreateFence(lastSignaled_, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)),
                  "CreateFence");
    device_.Check(fence_->SetName((std::wstring(name) + L" Fence").c_str()), "ID3D12Fence::SetName");
}

CommandQueue::~CommandQueue()
{
    WaitIdle(); // GPUが使っている間に壊さない
}

UINT64 CommandQueue::Execute(std::span<ID3D12CommandList* const> lists)
{
    queue_->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data()); // 結果は返らない
    return Signal();
}

UINT64 CommandQueue::Signal()
{
    device_.Check(queue_->Signal(fence_.Get(), lastSignaled_ + 1), "ID3D12CommandQueue::Signal");
    return ++lastSignaled_;
}

void CommandQueue::Wait(UINT64 value) const
{
    // 付けていない印を待つと、永遠に戻らない。
    if (value > lastSignaled_)
    {
        throw std::logic_error("まだ付けていないフェンスの値を待とうとしました");
    }
    if (!IsComplete(value))
    {
        // イベントの代わりにnullptrを渡すと、その値になるまで呼び出しから戻らない。
        device_.Check(fence_->SetEventOnCompletion(value, nullptr), "SetEventOnCompletion");
    }
    // デバイスが失われても待ちは終わる。成功と区別するために調べる。
    device_.CheckRemoved();
}

void CommandQueue::WaitFor(const CommandQueue& other, UINT64 value) const
{
    if (value > 0) // 0は、まだ何も送っていないという意味。待つ物がない
    {
        device_.Check(queue_->Wait(other.fence_.Get(), value), "ID3D12CommandQueue::Wait");
    }
}

void CommandQueue::WaitIdle() noexcept
{
    // デバイスが失われたときは、フェンスが最大値になるので待たずに戻る。
    if (fence_ && SUCCEEDED(queue_->Signal(fence_.Get(), lastSignaled_ + 1)))
    {
        ++lastSignaled_;
        fence_->SetEventOnCompletion(lastSignaled_, nullptr);
    }
}
