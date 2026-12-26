#include "GeometryCounter.h"

#include "Buffer.h"

#include <span>

GeometryCounter::GeometryCounter(const Device& device)
{
    const D3D12_QUERY_HEAP_DESC desc{
        .Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS1,
        .Count = ScopeCount * FrameRing::Count,
    };
    device.Check(device.Get()->CreateQueryHeap(&desc, IID_PPV_ARGS(&queries_)), "CreateQueryHeap");
    device.Check(queries_->SetName(L"Geometry Queries"), "ID3D12QueryHeap::SetName");
    readback_ = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizeof(*results_) * desc.Count, L"Geometry Readback");
    void* data = nullptr;
    device.Check(readback_->Map(0, nullptr, &data), "ID3D12Resource::Map");
    results_ = static_cast<const D3D12_QUERY_DATA_PIPELINE_STATISTICS1*>(data);
}

void GeometryCounter::BeginFrame(UINT frameIndex)
{
    frame_ = frameIndex;
    latest_ = {};
    for (const auto& result : std::span(results_ + std::size_t{ScopeCount} * frame_, used_[frame_]))
    {
        latest_.shaderRuns += result.VSInvocations + result.MSInvocations;
        latest_.triangles += result.IAPrimitives + result.MSPrimitives;
        latest_.drawnTriangles += result.CPrimitives;
    }
}

void GeometryCounter::Begin(ID3D12GraphicsCommandList* list, UINT scope) const
{
    list->BeginQuery(queries_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, ScopeCount * frame_ + scope);
}

void GeometryCounter::End(ID3D12GraphicsCommandList* list, UINT scope) const
{
    list->EndQuery(queries_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, ScopeCount * frame_ + scope);
}

void GeometryCounter::EndFrame(ID3D12GraphicsCommandList* list, UINT count)
{
    const UINT first = ScopeCount * frame_;
    used_[frame_] = count;
    list->ResolveQueryData(queries_.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS1, first, count, readback_.Get(),
                           sizeof(*results_) * UINT64{first});
}
