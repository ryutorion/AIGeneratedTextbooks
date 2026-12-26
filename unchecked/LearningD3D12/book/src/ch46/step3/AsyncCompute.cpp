#include "AsyncCompute.h"

AsyncCompute::AsyncCompute(const Device& device)
    : queue_(device, D3D12_COMMAND_LIST_TYPE_COMPUTE, L"Compute Queue"), timer_(device, queue_)
{
    for (UINT i = 0; i < FrameRing::Count; ++i)
    {
        commands_.emplace_back(device, D3D12_COMMAND_LIST_TYPE_COMPUTE, L"Compute List");
    }
}

void AsyncCompute::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    timer_.BeginFrame(frameIndex);
}
