#include "RayScene.h"

#include "Barrier.h"
#include "Buffer.h"
#include "Log.h"

#include <algorithm>
#include <cstddef>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr UINT64 Align(UINT64 value)
{
    constexpr UINT64 alignment = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT; // 256
    return (value + alignment - 1) / alignment * alignment;
}

// 加速構造を置くバッファー。
ComPtr<ID3D12Resource> CreateStructureBuffer(const Device& device, UINT64 size, const wchar_t* name)
{
    return CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, size, name,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS |
                            D3D12_RESOURCE_FLAG_RAYTRACING_ACCELERATION_STRUCTURE);
}

ComPtr<ID3D12Resource> CreateScratchBuffer(const Device& device, UINT64 size, const wchar_t* name)
{
    return CreateBuffer(device, D3D12_HEAP_TYPE_DEFAULT, size, name, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}
} // namespace

RayScene::RayScene(const Device& device, CommandQueue& queue, CommandContext& commands, const GeometryPool& geometry)
{
    // 1. 必要な大きさを調べ、1本のバッファーの中の置き場所を決める。
    struct Work
    {
        D3D12_RAYTRACING_GEOMETRY_DESC geometry;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs;
        UINT64 offset = 0;
        UINT64 scratchOffset = 0;
    };
    std::vector<Work> works(geometry.Count());
    UINT64 size = 0;
    UINT64 scratchSize = 0;
    for (UINT mesh = 0; mesh < geometry.Count(); ++mesh)
    {
        Work& work = works[mesh];
        work.geometry = geometry.RayGeometry(mesh);
        work.inputs = {
            .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
            // 1回だけ作って、何度もレイを当てる。作る時間より、当てる速さと大きさを優先する。
            .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
                     D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION,
            .NumDescs = 1,
            .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
            .pGeometryDescs = &work.geometry,
        };
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        device.Get()->GetRaytracingAccelerationStructurePrebuildInfo(&work.inputs, &info);
        work.offset = size;
        work.scratchOffset = scratchSize; // 同時に作るので、作業用のメモリも別々に要る
        size += Align(info.ResultDataMaxSizeInBytes);
        scratchSize += Align(info.ScratchDataSizeInBytes);
    }

    // 2. 作って、詰めた後の大きさを書かせる。
    const ComPtr<ID3D12Resource> loose = CreateStructureBuffer(device, size, L"Loose BLAS");
    const ComPtr<ID3D12Resource> scratch = CreateScratchBuffer(device, scratchSize, L"BLAS Scratch");
    const UINT64 sizesBytes = sizeof(UINT64) * works.size();
    const ComPtr<ID3D12Resource> sizes = CreateScratchBuffer(device, sizesBytes, L"Compacted Sizes");
    const ComPtr<ID3D12Resource> readback =
        CreateBuffer(device, D3D12_HEAP_TYPE_READBACK, sizesBytes, L"Compacted Sizes Readback");

    ID3D12GraphicsCommandList10* list = commands.Begin();
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> looseAddresses;
    for (const Work& work : works)
    {
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{
            .DestAccelerationStructureData = loose->GetGPUVirtualAddress() + work.offset,
            .Inputs = work.inputs,
            .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress() + work.scratchOffset,
        };
        list->BuildRaytracingAccelerationStructure(&build, 0, nullptr); // 間にバリアを置かず、並べて作らせる
        looseAddresses.push_back(build.DestAccelerationStructureData);
    }
    BufferBarrier(list, loose.Get(), BuildWrite, PostbuildRead);
    const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC postbuild{
        .DestBuffer = sizes->GetGPUVirtualAddress(),
        .InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE,
    };
    list->EmitRaytracingAccelerationStructurePostbuildInfo(&postbuild, static_cast<UINT>(works.size()),
                                                           looseAddresses.data());
    BufferBarrier(list, sizes.Get(), PostbuildWrite, CopySource);
    list->CopyBufferRegion(readback.Get(), 0, sizes.Get(), 0, sizesBytes);
    queue.Wait(queue.Execute(commands.End()));

    // 3. ちょうどの大きさのバッファーを作り、詰めながら写す。
    void* data = nullptr;
    device.Check(readback->Map(0, nullptr, &data), "ID3D12Resource::Map");
    const auto* const compacted = static_cast<const UINT64*>(data);
    UINT64 compactedSize = 0;
    for (std::size_t i = 0; i < works.size(); ++i)
    {
        meshAddresses_.push_back(compactedSize); // バッファーができたら、番地を足す
        compactedSize += Align(compacted[i]);
    }
    meshes_ = CreateStructureBuffer(device, compactedSize, L"BLAS");
    list = commands.Begin();
    for (std::size_t i = 0; i < works.size(); ++i)
    {
        meshAddresses_[i] += meshes_->GetGPUVirtualAddress();
        list->CopyRaytracingAccelerationStructure(meshAddresses_[i], looseAddresses[i],
                                                  D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
    }
    queue.Wait(queue.Execute(commands.End()));

    constexpr double kilobyte = 1024.0;
    Log("BLAS          : {}個、{:.1f}KBを{:.1f}KBに詰めた（作業用 {:.1f}KB）", works.size(),
        static_cast<double>(size) / kilobyte, static_cast<double>(compactedSize) / kilobyte,
        static_cast<double>(scratchSize) / kilobyte);
}
