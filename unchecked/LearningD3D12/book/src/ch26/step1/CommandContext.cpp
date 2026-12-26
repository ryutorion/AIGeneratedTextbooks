#include "CommandContext.h"

#include <string>

CommandContext::CommandContext(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name)
    : device_(device)
{
    device_.Check(device_.Get()->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator_)), "CreateCommandAllocator");
    device_.Check(allocator_->SetName((std::wstring(name) + L" Allocator").c_str()), "ID3D12CommandAllocator::SetName");

    // CreateCommandList1は、記録を終えた状態で作る。使うたびにBeginで始める形にそろう。
    device_.Check(device_.Get()->CreateCommandList1(0, type, D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(&list_)),
                  "CreateCommandList1");
    device_.Check(list_->SetName(name), "ID3D12GraphicsCommandList::SetName");
}

ID3D12GraphicsCommandList10* CommandContext::Begin()
{
    device_.Check(allocator_->Reset(), "ID3D12CommandAllocator::Reset");
    device_.Check(list_->Reset(allocator_.Get(), nullptr), "ID3D12GraphicsCommandList::Reset");
    return list_.Get();
}

ID3D12CommandList* CommandContext::End()
{
    // 記録中の間違いは、ここでまとめて返される。
    device_.Check(list_->Close(), "ID3D12GraphicsCommandList::Close");
    return list_.Get();
}
