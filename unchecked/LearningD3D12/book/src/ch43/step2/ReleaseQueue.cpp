#include "ReleaseQueue.h"

void ReleaseQueue::OnSubmitted(UINT64 finished)
{
    if (!waiting_.empty())
    {
        batches_.push_back({finished, std::exchange(waiting_, {})});
    }
}

void ReleaseQueue::Collect(const CommandQueue& queue)
{
    while (!batches_.empty() && queue.IsComplete(batches_.front().finished))
    {
        batches_.pop_front();
    }
}
