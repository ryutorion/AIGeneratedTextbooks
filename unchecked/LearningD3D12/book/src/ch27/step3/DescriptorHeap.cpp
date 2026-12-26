#include "DescriptorHeap.h"

#include <stdexcept>

DescriptorHeap::DescriptorHeap(const Device& device)
    : descriptorSize_(device.Get()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV))
{
    const D3D12_DESCRIPTOR_HEAP_DESC desc{
        .Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        .NumDescriptors = Capacity,
        .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
    };
    device.Check(device.Get()->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap_)), "CreateDescriptorHeap");
    device.Check(heap_->SetName(L"Shader Descriptor Heap"), "ID3D12DescriptorHeap::SetName");
}

DescriptorRange DescriptorHeap::Allocate(UINT count)
{
    const auto first = indices_.Allocate(count);
    if (!first)
    {
        throw std::runtime_error("ディスクリプタヒープに、続いた空きがありません");
    }
    return {*this, *first, count};
}

DescriptorRange::~DescriptorRange()
{
    if (heap_)
    {
        heap_->indices_.Free(first_, count_);
    }
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorRange::Cpu(UINT index) const
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap_->heap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{first_ + index} * heap_->descriptorSize_;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE DescriptorRange::Gpu(UINT index) const
{
    D3D12_GPU_DESCRIPTOR_HANDLE handle = heap_->heap_->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += UINT64{first_ + index} * heap_->descriptorSize_;
    return handle;
}
