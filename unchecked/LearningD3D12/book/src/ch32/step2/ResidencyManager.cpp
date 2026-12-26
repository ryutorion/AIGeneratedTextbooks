#include "ResidencyManager.h"

#include "FrameRing.h"

#include <algorithm>

ResidencyManager::ResidencyManager(const Device& device) : device_(device)
{
    device_.Check(device_.Get()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
    device_.Check(fence_->SetName(L"Residency Fence"), "ID3D12Fence::SetName");
}

std::size_t ResidencyManager::Add(ID3D12Heap* heap)
{
    heaps_.push_back(heap);
    states_.push_back({.size = heap->GetDesc().SizeInBytes, .lastUsed = frame_, .isResident = true});
    loads_.push_back(0);
    return heaps_.size() - 1;
}

UINT64 ResidencyManager::ResidentBytes() const
{
    UINT64 total = 0;
    for (const ResidencyState& state : states_)
    {
        total += state.isResident ? state.size : 0;
    }
    return total;
}

void ResidencyManager::Update(std::span<const std::size_t> wanted, UINT64 limit)
{
    ++frame_;

    // 予算のうち、登録していない物が使っている分は、減らせない。1割は、急な変化に備えて空けておく。
    const Device::VideoMemory memory = device_.QueryVideoMemory();
    const UINT64 resident = ResidentBytes();
    const UINT64 others = memory.usage - std::min(memory.usage, resident);
    const UINT64 target = memory.budget / 10 * 9;
    limit = std::min(limit, target - std::min(target, others));

    // 枠の数だけ前のフレームは、GPUが終えている。
    const std::uint64_t finished = frame_ - std::min<std::uint64_t>(frame_, FrameRing::Count);
    const ResidencyPlan plan = PlanResidency(states_, wanted, limit, finished);

    std::vector<ID3D12Pageable*> objects;
    for (const std::size_t index : plan.evict)
    {
        if (fence_->GetCompletedValue() < loads_[index])
        {
            continue; // 読み込みの途中。終わってから追い出す
        }
        objects.push_back(heaps_[index]);
        states_[index].isResident = false;
    }
    if (!objects.empty())
    {
        device_.Check(device_.Get()->Evict(static_cast<UINT>(objects.size()), objects.data()), "Evict");
    }

    objects.clear();
    for (const std::size_t index : plan.load)
    {
        objects.push_back(heaps_[index]);
    }
    if (!objects.empty())
    {
        // 終わるのを待たない。予算を超えるなら失敗させ、次のフレームでやり直す。
        const HRESULT hr = device_.Get()->EnqueueMakeResident(D3D12_RESIDENCY_FLAG_DENY_OVERBUDGET,
                                                              static_cast<UINT>(objects.size()), objects.data(),
                                                              fence_.Get(), lastLoad_ + 1);
        if (hr == E_OUTOFMEMORY)
        {
            return;
        }
        device_.Check(hr, "EnqueueMakeResident");
        ++lastLoad_;
        for (const std::size_t index : plan.load)
        {
            states_[index].isResident = true;
            loads_[index] = lastLoad_;
        }
    }
}

bool ResidencyManager::Use(std::size_t index)
{
    if (!states_[index].isResident || fence_->GetCompletedValue() < loads_[index])
    {
        return false;
    }
    states_[index].lastUsed = frame_;
    return true;
}
