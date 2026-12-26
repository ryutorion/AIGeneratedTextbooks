#include "FrameRing.h"

#include <format>
#include <span>
#include <vector>

FrameRing::FrameRing(const Device& device, CommandQueue& queue) : device_(device), queue_(queue) {}

FrameRing::~FrameRing()
{
    queue_.WaitIdle(); // どの枠も、GPUが使っていない状態で壊す
}

void FrameRing::WaitForFreeSlot() const
{
    queue_.Wait(slots_[index_].finished);
}

void FrameRing::BeginFrame(std::size_t listCount)
{
    WaitForFreeSlot(); // 待ち忘れると、GPUが読んでいる命令を上書きしてしまう
    releases_.Collect(queue_);

    Slot& slot = slots_[index_];
    while (slot.lists.size() < listCount)
    {
        slot.lists.emplace_back(device_, std::format(L"Frame {} List {}", index_, slot.lists.size()).c_str());
    }
    slot.listCount = listCount;
}

void FrameRing::EndFrame(SwapChain& swapChain)
{
    Slot& slot = slots_[index_];
    std::vector<ID3D12CommandList*> lists;
    for (std::size_t i = 0; i < slot.listCount; ++i)
    {
        lists.push_back(slot.lists[i].closed);
    }
    std::span<ID3D12CommandList* const> remaining = lists;
    if (wait_.queue)
    {
        // 待つ前と後で、2回に分けて送る。待つのは、後の分だけ。
        if (wait_.index > 0)
        {
            queue_.Execute(remaining.first(wait_.index));
            remaining = remaining.subspan(wait_.index);
        }
        queue_.WaitFor(*wait_.queue, wait_.value);
        wait_ = {};
    }
    slot.finished = queue_.Execute(remaining);
    lastSubmitted_ = slot.finished;
    releases_.OnSubmitted(slot.finished);
    swapChain.Present();
    index_ = (index_ + 1) % Count;
}
