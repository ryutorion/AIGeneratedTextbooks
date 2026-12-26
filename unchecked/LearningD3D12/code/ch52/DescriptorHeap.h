#pragma once

#include "Device.h"
#include "IndexAllocator.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <utility>

class DescriptorHeap;

// ヒープから借りている、続いた番号の範囲。壊れるときに返す。GPUが使い終わってから壊すこと。
class DescriptorRange
{
public:
    DescriptorRange() = default;
    DescriptorRange(DescriptorHeap& heap, UINT first, UINT count) : heap_(&heap), first_(first), count_(count) {}
    ~DescriptorRange();

    DescriptorRange(DescriptorRange&& other) noexcept
        : heap_(std::exchange(other.heap_, nullptr)), first_(other.first_), count_(other.count_)
    {
    }
    DescriptorRange& operator=(DescriptorRange&& other) noexcept
    {
        std::swap(heap_, other.heap_); // 今までの範囲は、otherが壊れるときに返る
        std::swap(first_, other.first_);
        std::swap(count_, other.count_);
        return *this;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT index = 0) const; // 書き込むときの番地
    D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT index = 0) const; // 描画で指定するときの番地
    UINT Index(UINT index = 0) const { return first_ + index; } // シェーダーのResourceDescriptorHeapで使う番号

private:
    DescriptorHeap* heap_ = nullptr;
    UINT first_ = 0;
    UINT count_ = 0;
};

// シェーダーから見えるディスクリプタ（SRV、UAV、CBV）を並べる、ただ1つの配列。
class DescriptorHeap
{
public:
    static constexpr UINT Capacity = 4096;

    explicit DescriptorHeap(const Device& device);

    DescriptorHeap(const DescriptorHeap&) = delete; // DescriptorRangeが、このオブジェクトの番地を覚えている
    DescriptorHeap& operator=(const DescriptorHeap&) = delete;

    // 空いている番号を、続けてcount個借りる。
    DescriptorRange Allocate(UINT count = 1);

    ID3D12DescriptorHeap* Get() const { return heap_.Get(); }
    UINT FreeCount() const { return indices_.FreeCount(); }

private:
    friend class DescriptorRange;

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    UINT descriptorSize_ = 0;
    IndexAllocator indices_{Capacity};
};
