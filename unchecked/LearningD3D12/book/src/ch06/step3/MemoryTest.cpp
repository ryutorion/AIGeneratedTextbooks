#include "MemoryTest.h"

#include "Buffer.h"
#include "Log.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT64 MiB = 1024 * 1024;
constexpr UINT64 TestSize = 256 * MiB;

// コピーを1つ送って、終わるまで待つ。
void Copy(CommandQueue& queue, CommandContext& commands, ID3D12Resource* destination, ID3D12Resource* source,
          UINT64 size)
{
    commands.Begin()->CopyBufferRegion(destination, 0, source, 0, size);
    queue.Wait(queue.Execute(commands.End()));
}

// 5回試し、最も速かった回の速さを表示する。ほかの仕事に邪魔された回を除くため。
template <typename Work> void Measure(std::string_view label, UINT64 size, Work work)
{
    using Clock = std::chrono::steady_clock;
    double best = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        const Clock::time_point start = Clock::now();
        work();
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        best = std::max(best, static_cast<double>(size) / seconds);
    }
    Log("{} : {:8.2f} GB/s", label, best / 1e9);
}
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

void CopyRoundTrip(const Device& device, CommandQueue& queue, CommandContext& commands)
{
    std::array<std::uint32_t, 1024> sent{};
    std::iota(sent.begin(), sent.end(), 1u); // 1, 2, 3, …

    const ComPtr<ID3D12Resource> upload = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, sizeof(sent), L"Upload");
    const ComPtr<ID3D12Resource> vram = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, sizeof(sent), L"VRAM");
    const ComPtr<ID3D12Resource> readback = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizeof(sent), L"Readback");

    // 1. CPUが、アップロードヒープに書く。
    constexpr D3D12_RANGE noRead{}; // CPUは読まない、という宣言
    void* mapped = nullptr;
    device.Check(upload->Map(0, &noRead, &mapped), "ID3D12Resource::Map");
    std::memcpy(mapped, sent.data(), sizeof(sent));
    upload->Unmap(0, nullptr); // 全体を書いた

    // 2. GPUが、VRAMへコピーし、さらにリードバックヒープへコピーする。
    //    1回の送信にまとめるには、間に「バリア」が必要になる。第10章で説明する。
    Copy(queue, commands, vram.Get(), upload.Get(), sizeof(sent));
    Copy(queue, commands, readback.Get(), vram.Get(), sizeof(sent));

    // 3. GPUが終えた後で、CPUが読む。
    std::array<std::uint32_t, 1024> received{};
    constexpr D3D12_RANGE readAll{.Begin = 0, .End = sizeof(received)};
    device.Check(readback->Map(0, &readAll, &mapped), "ID3D12Resource::Map");
    std::memcpy(received.data(), mapped, sizeof(received));
    readback->Unmap(0, &noRead); // 何も書いていない

    if (received != sent)
    {
        throw std::runtime_error("GPUから戻った値が、送った値と違います");
    }
    Log("GPUの往復     : {}個の値が一致 (先頭 {}、末尾 {})", received.size(), received.front(), received.back());
}

void MeasureBandwidth(const Device& device, CommandQueue& queue, CommandContext& commands)
{
    // CPUが読むと極端に遅いヒープがある。読む量だけを小さくする。
    constexpr UINT64 readSize = 1 * MiB;
    std::vector<std::byte> local(TestSize, std::byte{1});

    const auto measureCpu = [&](std::string_view name, ID3D12Resource* buffer)
    {
        void* mapped = nullptr;
        device.Check(buffer->Map(0, nullptr, &mapped), "ID3D12Resource::Map");
        Measure(std::format("CPUが書く {}", name), TestSize, [&] { std::memcpy(mapped, local.data(), TestSize); });
        Measure(std::format("CPUが読む {}", name), readSize, [&] { std::memcpy(local.data(), mapped, readSize); });
        buffer->Unmap(0, nullptr);
    };
    const auto measureGpu = [&](std::string_view label, ID3D12Resource* destination, ID3D12Resource* source)
    { Measure(label, TestSize, [&] { Copy(queue, commands, destination, source, TestSize); }); };

    const ComPtr<ID3D12Resource> upload = CreateBuffer(device, D3D12_HEAP_TYPE_UPLOAD, TestSize, L"Upload");
    const ComPtr<ID3D12Resource> readback = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, TestSize, L"Readback");
    const ComPtr<ID3D12Resource> vramA = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, TestSize, L"VRAM A");
    const ComPtr<ID3D12Resource> vramB = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, TestSize, L"VRAM B");

    measureCpu("UPLOAD    ", upload.Get());
    measureCpu("READBACK  ", readback.Get());
    if (device.Features().gpuUploadHeap)
    {
        const ComPtr<ID3D12Resource> direct =
            CreateBuffer(device, D3D12_HEAP_TYPE_GPU_UPLOAD, TestSize, L"GPU Upload");
        measureCpu("GPU_UPLOAD", direct.Get());
    }
    measureGpu("GPUコピー UPLOAD  -> VRAM    ", vramA.Get(), upload.Get());
    measureGpu("GPUコピー VRAM    -> VRAM    ", vramB.Get(), vramA.Get());
    measureGpu("GPUコピー VRAM    -> READBACK", readback.Get(), vramB.Get());
}
