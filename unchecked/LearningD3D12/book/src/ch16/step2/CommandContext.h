#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

// 命令を記録するコマンドリストと、その置き場所になるアロケーターの組。
class CommandContext
{
public:
    CommandContext(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name);

    CommandContext(const CommandContext&) = delete;
    CommandContext& operator=(const CommandContext&) = delete;

    // 前回の記録を捨てて、記録を始める。前回送った仕事をGPUが終えてから呼ぶ。
    ID3D12GraphicsCommandList10* Begin();

    // 記録を終える。戻り値を、CommandQueue::Executeに渡す。
    ID3D12CommandList* End();

private:
    const Device& device_;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList10> list_;
};
