#pragma once

#include "Device.h"
#include "FrameRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <span>
#include <type_traits>

// 1フレームだけ使う値を、GPUへ渡す場所。フレームの枠ごとに区画を分け、区画の先頭から詰めて書く。
class UploadRing
{
public:
    UploadRing(const Device& device, UINT64 bytesPerFrame, const wchar_t* name);

    // 区画を選び、先頭から書き直す。枠が空いてから呼ぶこと。
    void BeginFrame(UINT frameIndex);

    // 値を書き、GPUから見た番地を返す。定数バッファーとして読める位置に置く。
    template <typename T> D3D12_GPU_VIRTUAL_ADDRESS Write(const T& value)
    {
        return WriteBytes(std::as_bytes(std::span(&value, 1)), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    }

    // 並んだ値を書く場所を取る。戻り値のcpuに書き、gpuの番地をシェーダーに渡す。cpuからは読まないこと。
    template <typename T> struct Array
    {
        std::span<T> cpu;
        D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    };
    template <typename T> Array<T> AllocateArray(std::size_t count)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        const Block block = Allocate(count * sizeof(T), 16);
        return {{reinterpret_cast<T*>(block.cpu), count}, block.gpu};
    }

private:
    struct Block
    {
        std::byte* cpu = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    };
    Block Allocate(UINT64 size, UINT64 alignment);
    D3D12_GPU_VIRTUAL_ADDRESS WriteBytes(std::span<const std::byte> bytes, UINT64 alignment);

    Microsoft::WRL::ComPtr<ID3D12Resource> buffer_;
    std::byte* mapped_ = nullptr;
    UINT64 bytesPerFrame_ = 0;
    UINT64 position_ = 0; // 次に書く位置
    UINT64 end_ = 0;      // 今の区画の終わり
};
