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

UINT DescriptorHeap::Allocate(UINT count)
{
    if (count > Capacity - used_)
    {
        throw std::runtime_error("ディスクリプタヒープがいっぱいです");
    }
    const UINT first = used_;
    used_ += count;
    return first;
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::Cpu(UINT index) const
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{index} * descriptorSize_;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE DescriptorHeap::Gpu(UINT index) const
{
    D3D12_GPU_DESCRIPTOR_HANDLE handle = heap_->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += UINT64{index} * descriptorSize_;
    return handle;
}
