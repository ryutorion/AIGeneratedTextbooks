#include "GpuMemory.h"

#include "Aftermath.h"
#include "Log.h"

#include <cstddef>
#include <cstdint>
#include <optional>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT64 UnitSize = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT; // 64KB。どのリソースも、この倍数に置ける
constexpr UINT64 BlockSize = 64 * 1024 * 1024;
constexpr UINT64 LargeSize = 16 * 1024 * 1024; // これ以上の物には、専用のヒープを作る
}

GpuMemory::Allocation GpuMemory::Allocate(UINT64 size)
{
    const UINT count = static_cast<UINT>((size + UnitSize - 1) / UnitSize);
    if (size >= LargeSize)
    {
        std::unique_ptr<Block> block = CreateBlock(count * UnitSize); // 時間がかかるので、鍵を取る前に作る
        block->isShared = false;
        Allocation allocation(*this, *block, block->units.Allocate(count).value(), count);
        const std::scoped_lock lock(mutex_);
        blocks_.push_back(std::move(block));
        return allocation;
    }
    const std::scoped_lock lock(mutex_);
    for (const std::unique_ptr<Block>& block : blocks_)
    {
        if (!block->isShared)
        {
            continue;
        }
        if (const std::optional<std::uint32_t> first = block->units.Allocate(count))
        {
            return {*this, *block, *first, count};
        }
    }
    Block& block = *blocks_.emplace_back(CreateBlock(BlockSize));
    return {*this, block, block.units.Allocate(count).value(), count};
}

std::unique_ptr<GpuMemory::Block> GpuMemory::CreateBlock(UINT64 size) const
{
    const D3D12_HEAP_DESC desc{
        .SizeInBytes = size,
        .Properties = {.Type = D3D12_HEAP_TYPE_DEFAULT},
        .Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT,
        .Flags = D3D12_HEAP_FLAG_CREATE_NOT_ZEROED, // どのリソースも、使う前に自分で書く
    };
    ComPtr<ID3D12Heap> heap;
    device_.Check(device_.Get()->CreateHeap(&desc, IID_PPV_ARGS(&heap)), "CreateHeap");
    device_.Check(heap->SetName(L"GPU Memory"), "ID3D12Heap::SetName");
    return std::make_unique<Block>(std::move(heap), size, IndexAllocator(static_cast<UINT>(size / UnitSize)));
}

void GpuMemory::Free(Block& block, UINT first, UINT count)
{
    std::unique_ptr<Block> unused; // 先に宣言し、鍵を返した後で壊す
    const std::scoped_lock lock(mutex_);
    block.units.Free(first, count);
    if (!block.isShared) // 専用のヒープは、使い終わったら消す
    {
        const auto found = std::ranges::find(blocks_, &block, &std::unique_ptr<Block>::get);
        unused = std::move(*found);
        blocks_.erase(found);
    }
}

void GpuMemory::LogUsage() const
{
    const std::scoped_lock lock(mutex_);
    constexpr double unitsPerMegabyte = 1024.0 * 1024.0 / UnitSize;
    std::size_t largeCount = 0;
    double largeTotal = 0.0;
    for (const std::unique_ptr<Block>& block : blocks_)
    {
        const double total = static_cast<double>(block->size / UnitSize) / unitsPerMegabyte;
        if (!block->isShared)
        {
            ++largeCount;
            largeTotal += total;
            continue;
        }
        Log("ヒープ        : {:.0f}MB、空き {:.1f}MB (続いた空きは最大 {:.1f}MB)", total,
            block->units.FreeCount() / unitsPerMegabyte, block->units.LargestFree() / unitsPerMegabyte);
    }
    Log("専用のヒープ  : {}個、合計 {:.0f}MB", largeCount, largeTotal);
}

GpuMemory::Allocation::~Allocation()
{
    if (memory_)
    {
        memory_->Free(*block_, first_, count_);
    }
}

ID3D12Heap* GpuMemory::Allocation::Heap() const
{
    return block_->heap.Get();
}

UINT64 GpuMemory::Allocation::Offset() const
{
    return first_ * UnitSize;
}

GpuResource::GpuResource(const Device& device, GpuMemory& memory, const D3D12_RESOURCE_DESC1& desc,
                         D3D12_BARRIER_LAYOUT layout, const D3D12_CLEAR_VALUE* clear, const wchar_t* name)
{
    // 必要な大きさは、GPUによって違う。画素数から計算せず、必ず尋ねる。
    D3D12_RESOURCE_ALLOCATION_INFO1 unused{};
    const D3D12_RESOURCE_ALLOCATION_INFO info = device.Get()->GetResourceAllocationInfo2(0, 1, &desc, &unused);
    allocation_ = memory.Allocate(info.SizeInBytes);
    device.Check(device.Get()->CreatePlacedResource2(allocation_.Heap(), allocation_.Offset(), &desc, layout, clear, 0,
                                                     nullptr, IID_PPV_ARGS(&resource_)),
                 "CreatePlacedResource2");
    device.Check(resource_->SetName(name), "ID3D12Resource::SetName");
    NameForAftermath(resource_.Get());
}
