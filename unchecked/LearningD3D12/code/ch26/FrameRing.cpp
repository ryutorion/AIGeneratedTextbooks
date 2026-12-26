#include "FrameRing.h"

#include <format>

FrameRing::FrameRing(const Device& device, CommandQueue& queue) : queue_(queue)
{
    for (UINT i = 0; i < Count; ++i)
    {
        slots_[i].commands.emplace(device, D3D12_COMMAND_LIST_TYPE_DIRECT, std::format(L"Frame {} List", i).c_str());
    }
}

FrameRing::~FrameRing()
{
    queue_.WaitIdle(); // どの枠も、GPUが使っていない状態で壊す
}

void FrameRing::WaitForFreeSlot() const
{
    queue_.Wait(slots_[index_].finished);
}

ID3D12GraphicsCommandList10* FrameRing::BeginFrame()
{
    WaitForFreeSlot(); // 待ち忘れると、GPUが読んでいる命令を上書きしてしまう
    releases_.Collect(queue_);
    return slots_[index_].commands->Begin();
}

void FrameRing::EndFrame(SwapChain& swapChain)
{
    Slot& slot = slots_[index_];
    slot.finished = queue_.Execute(slot.commands->End());
    releases_.OnSubmitted(slot.finished);
    swapChain.Present();
    index_ = (index_ + 1) % Count;
}
