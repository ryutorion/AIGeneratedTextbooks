#include "GpuTimer.h"

#include "Buffer.h"

#include <algorithm>
#include <stdexcept>

GpuTimer::GpuTimer(const Device& device, const CommandQueue& queue)
{
    const D3D12_QUERY_HEAP_DESC desc{
        .Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP,
        .Count = QueriesPerFrame * FrameRing::Count,
    };
    device.Check(device.Get()->CreateQueryHeap(&desc, IID_PPV_ARGS(&queries_)), "CreateQueryHeap");
    device.Check(queries_->SetName(L"Timestamp Queries"), "ID3D12QueryHeap::SetName");

    readback_ = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizeof(UINT64) * desc.Count, L"Timestamp Readback");
    void* data = nullptr;
    device.Check(readback_->Map(0, nullptr, &data), "ID3D12Resource::Map");
    ticks_ = static_cast<const UINT64*>(data);

    UINT64 frequency = 0; // 1秒間に進む目盛りの数。GPUの動作周波数とは別のもの
    device.Check(queue.Get()->GetTimestampFrequency(&frequency), "GetTimestampFrequency");
    millisecondsPerTick_ = 1000.0 / static_cast<double>(frequency);
}

void GpuTimer::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    std::vector<std::string_view>& scopes = scopes_[frame_];
    for (std::size_t i = 0; i < scopes.size(); ++i)
    {
        const UINT64* const pair = ticks_ + QueriesPerFrame * std::size_t{frame_} + i * 2;
        AddResult(scopes[i], static_cast<double>(pair[1] - pair[0]) * millisecondsPerTick_);
    }
    scopes.clear();
}

void GpuTimer::AddResult(std::string_view name, double milliseconds)
{
    const auto found = std::ranges::find(results_, name, &Result::name);
    if (found == results_.end())
    {
        results_.push_back({name, milliseconds, milliseconds});
        return;
    }
    found->latest = milliseconds;
    // 1フレームごとの値は揺れる。新しい値を5%ずつ混ぜて、ならす。
    found->milliseconds += (milliseconds - found->milliseconds) * 0.05;
}

void GpuTimer::EndFrame(ID3D12GraphicsCommandList* list) const
{
    const UINT count = static_cast<UINT>(scopes_[frame_].size()) * 2;
    if (count > 0)
    {
        const UINT first = QueriesPerFrame * frame_;
        list->ResolveQueryData(queries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first, count, readback_.Get(),
                               sizeof(UINT64) * first);
    }
}

UINT GpuTimer::Reserve(std::string_view name)
{
    std::vector<std::string_view>& scopes = scopes_[frame_];
    if (scopes.size() == MaxScopes)
    {
        throw std::runtime_error("GpuTimer: 1フレームで測れる区間の数を超えました");
    }
    scopes.push_back(name);
    return static_cast<UINT>(scopes.size() - 1);
}

void GpuTimer::Stamp(ID3D12GraphicsCommandList* list, UINT scope, UINT end) const
{
    // 時刻の記録には、EndQueryだけを使う。
    list->EndQuery(queries_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, QueriesPerFrame * frame_ + scope * 2 + end);
}
