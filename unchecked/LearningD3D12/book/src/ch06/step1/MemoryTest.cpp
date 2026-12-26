#include "MemoryTest.h"

#include "Buffer.h"
#include "Log.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <string_view>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT64 MiB = 1024 * 1024;
constexpr UINT64 TestSize = 256 * MiB;
} // namespace

void ShowHeapLocations(const Device& device)
{
    const auto show = [&device](std::string_view label, D3D12_HEAP_TYPE type)
    {
        const Device::MemoryUsage before = device.QueryMemoryUsage();
        const ComPtr<ID3D12Resource> buffer = CreateBuffer(device, type, TestSize, L"Location Test");
        const Device::MemoryUsage after = device.QueryMemoryUsage();

        // 減ることもあるので、符号付きで引く。
        const auto delta = [](UINT64 from, UINT64 to)
        { return (static_cast<std::int64_t>(to) - static_cast<std::int64_t>(from)) / static_cast<std::int64_t>(MiB); };
        Log("{} : VRAM {:+} MiB、メインメモリ {:+} MiB", label, delta(before.local, after.local),
            delta(before.nonLocal, after.nonLocal));
    };
    show("DEFAULT      ", D3D12_HEAP_TYPE_DEFAULT);
    show("UPLOAD       ", D3D12_HEAP_TYPE_UPLOAD);
    show("READBACK     ", D3D12_HEAP_TYPE_READBACK);
    if (device.Features().gpuUploadHeap)
    {
        show("GPU_UPLOAD   ", D3D12_HEAP_TYPE_GPU_UPLOAD);
    }
}
