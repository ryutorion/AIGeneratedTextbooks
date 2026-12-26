#include "ComputeTest.h"

#include "Buffer.h"
#include "Log.h"
#include "Pipeline.h"
#include "Shader.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT GroupSize = 64; // HLSLのnumthreadsと合わせる

struct LaneInfo // Lanes.hlslのLaneInfoと同じ並び
{
    std::uint32_t lane;
    std::uint32_t laneCount;
    std::uint32_t firstThread;
};

// シェーダーを動かして、書かれた値を読む。Elementは、HLSLのバッファーの要素と同じ形にする。
template <typename Element>
std::vector<Element> Run(const Device& device, CommandQueue& queue, CommandContext& commands,
                         const wchar_t* shaderFile, UINT groupCount)
{
    const ComPtr<ID3D12RootSignature> rootSignature = CreateOutputRootSignature(device, L"Output Root Signature");
    const ComPtr<ID3D12PipelineState> pipeline =
        CreateComputePipeline(device, rootSignature.Get(), LoadShader(shaderFile), shaderFile);

    std::vector<Element> result(std::size_t{groupCount} * GroupSize);
    const UINT64 size = result.size() * sizeof(Element);
    const ComPtr<ID3D12Resource> output = CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, size, L"Output",
                                                       D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> readback = CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, size, L"Readback");

    // 1. シェーダーを動かす。
    ID3D12GraphicsCommandList10* list = commands.Begin();
    list->SetComputeRootSignature(rootSignature.Get());
    list->SetPipelineState(pipeline.Get());
    list->SetComputeRootUnorderedAccessView(0, output->GetGPUVirtualAddress());
    list->Dispatch(groupCount, 1, 1);
    queue.Wait(queue.Execute(commands.End()));

    // 2. 別の送信で、CPUから読める場所へコピーする。1回にまとめるには、第10章のバリアが必要になる。
    commands.Begin()->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, size);
    queue.Wait(queue.Execute(commands.End()));

    // 3. CPUで読む。
    const D3D12_RANGE readAll{.Begin = 0, .End = static_cast<SIZE_T>(size)};
    constexpr D3D12_RANGE noWrite{};
    void* mapped = nullptr;
    device.Check(readback->Map(0, &readAll, &mapped), "ID3D12Resource::Map");
    std::memcpy(result.data(), mapped, static_cast<std::size_t>(size));
    readback->Unmap(0, &noWrite);
    return result;
}
} // namespace

void ComputeNumbers(const Device& device, CommandQueue& queue, CommandContext& commands)
{
    const std::vector<std::uint32_t> numbers = Run<std::uint32_t>(device, queue, commands, L"Numbers.cso", 16);
    for (std::size_t i = 0; i < numbers.size(); ++i)
    {
        if (numbers[i] != i * 2 + 1)
        {
            throw std::runtime_error(std::format("GPUの計算結果が違います: {}番目が{}", i, numbers[i]));
        }
    }
    Log("GPUの計算     : {}個の奇数が一致 (先頭 {}、末尾 {})", numbers.size(), numbers.front(), numbers.back());
}

void ShowLanes(const Device& device, CommandQueue& queue, CommandContext& commands)
{
    const std::vector<LaneInfo> threads = Run<LaneInfo>(device, queue, commands, L"Lanes.cso", 2);

    // 同じウェーブで、レーンの番号も1ずつ増える範囲を、1行にまとめる。
    std::size_t begin = 0;
    for (std::size_t i = 1; i <= threads.size(); ++i)
    {
        if (i < threads.size() && threads[i].firstThread == threads[begin].firstThread &&
            threads[i].lane == threads[i - 1].lane + 1)
        {
            continue;
        }
        Log("スレッド      : {:3}〜{:3} = レーン{}〜{} (幅{}、ウェーブの先頭はスレッド{})", begin, i - 1,
            threads[begin].lane, threads[i - 1].lane, threads[begin].laneCount, threads[begin].firstThread);
        begin = i;
    }
}
