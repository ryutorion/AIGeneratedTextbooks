#pragma once

#include "Device.h"
#include "IndexAllocator.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

// VRAMの大きなヒープを、分けて貸し出す。どのスレッドから使ってもよい。
class GpuMemory
{
public:
    // ヒープの1区画。壊れるときに返す。GPUが使い終わってから壊すこと。
    class Allocation;

    explicit GpuMemory(const Device& device) : device_(device) {}

    GpuMemory(const GpuMemory&) = delete; // Allocationが、このオブジェクトの番地を覚えている
    GpuMemory& operator=(const GpuMemory&) = delete;

    Allocation Allocate(UINT64 size);

    // ヒープの大きさと使用中の量を、記録に残す。
    void LogUsage() const;

private:
    struct Block
    {
        Microsoft::WRL::ComPtr<ID3D12Heap> heap;
        UINT64 size = 0;
        IndexAllocator units; // 64KBを1つと数える
        bool isShared = true; // falseなら、1つの大きなリソースだけが使う
    };
    std::unique_ptr<Block> CreateBlock(UINT64 size) const;
    void Free(Block& block, UINT first, UINT count);

    const Device& device_;
    mutable std::mutex mutex_;                   // blocks_と、その中のunitsを守る
    std::vector<std::unique_ptr<Block>> blocks_; // Blockの番地は、増やしても変わらない

public:
    class Allocation
    {
    public:
        Allocation() = default;
        Allocation(GpuMemory& memory, Block& block, UINT first, UINT count)
            : memory_(&memory), block_(&block), first_(first), count_(count)
        {
        }
        ~Allocation();
        Allocation(Allocation&& other) noexcept { *this = std::move(other); }
        Allocation& operator=(Allocation&& other) noexcept
        {
            std::swap(memory_, other.memory_); // 今までの区画は、otherが壊れるときに返る
            std::swap(block_, other.block_);
            std::swap(first_, other.first_);
            std::swap(count_, other.count_);
            return *this;
        }

        ID3D12Heap* Heap() const;
        UINT64 Offset() const;

    private:
        GpuMemory* memory_ = nullptr;
        Block* block_ = nullptr;
        UINT first_ = 0;
        UINT count_ = 0;
    };
};

// ヒープの中に置いたリソースと、その区画。
class GpuResource
{
public:
    GpuResource() = default;

    // 必要な大きさを調べて区画を借り、リソースを作る。中身は、不定のままになる。
    GpuResource(const Device& device, GpuMemory& memory, const D3D12_RESOURCE_DESC1& desc,
                D3D12_BARRIER_LAYOUT layout, const D3D12_CLEAR_VALUE* clear, const wchar_t* name);

    ID3D12Resource* Get() const { return resource_.Get(); }
    ID3D12Heap* Heap() const { return allocation_.Heap(); }
    ID3D12Resource* operator->() const { return resource_.Get(); }

private:
    GpuMemory::Allocation allocation_;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource_; // 先に壊れて、その後で区画を返す
};
