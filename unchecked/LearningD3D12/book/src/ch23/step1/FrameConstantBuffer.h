#pragma once

#include "Buffer.h"
#include "Device.h"
#include "FrameRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstring>
#include <type_traits>

// 毎フレーム書き換える定数バッファー。GPUが読んでいる最中の値を壊さないよう、フレームの枠ごとに場所を分ける。
template <typename T>
class FrameConstantBuffer
{
    static_assert(std::is_trivially_copyable_v<T>);

public:
    FrameConstantBuffer(const Device& device, const wchar_t* name)
        : buffer_(CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, Stride * FrameRing::Count, name))
    {
        constexpr D3D12_RANGE noRead{}; // CPUからは読まない
        void* data = nullptr;
        device.Check(buffer_->Map(0, &noRead, &data), "ID3D12Resource::Map");
        mapped_ = static_cast<std::byte*>(data); // UPLOADヒープは、対応付けたまま使ってよい
    }

    // 枠の場所に書き、GPUから見た番地を返す。枠が空いてから呼ぶこと。
    D3D12_GPU_VIRTUAL_ADDRESS Write(UINT frameIndex, const T& value) const
    {
        const UINT64 offset = Stride * frameIndex;
        std::memcpy(mapped_ + offset, &value, sizeof(T));
        return buffer_->GetGPUVirtualAddress() + offset;
    }

private:
    static constexpr UINT64 Alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT; // 256
    static constexpr UINT64 Stride = (sizeof(T) + Alignment - 1) / Alignment * Alignment;

    Microsoft::WRL::ComPtr<ID3D12Resource> buffer_;
    std::byte* mapped_ = nullptr;
};
