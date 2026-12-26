#include "RayScene.h"

#include "Barrier.h"
#include "Buffer.h"
#include "Culling.h"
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

// TLASの作り方。番地のないまま渡すと、大きさを調べるのに使える。
D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS SceneInputs(UINT count, D3D12_GPU_VIRTUAL_ADDRESS instances)
{
    return {
        .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
        .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
        .NumDescs = count,
        .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
        .InstanceDescs = instances,
    };
}

// 行ベクトルの4×4を、列ベクトルの3×4へ。転置して、いつも(0, 0, 0, 1)になる最後の行を落とす。
void SetTransform(D3D12_RAYTRACING_INSTANCE_DESC& instance, const Float4x4& world)
{
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            instance.Transform[row][column] = world.m[column][row];
        }
    }
}
} // namespace

RayScene::RayScene(const Device& device, CommandQueue& queue, CommandContext& commands,
                   DescriptorHeap& descriptors, const GeometryPool& geometry)
    : view_(descriptors.Allocate())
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

    // 4. TLASは、中身が変わっても作り直せるよう、最大の数で場所を取る。
    const auto inputs = SceneInputs(Culling::MaxObjects, 0);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device.Get()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    scene_ = CreateStructureBuffer(device, info.ResultDataMaxSizeInBytes, L"TLAS");
    sceneScratch_ = CreateScratchBuffer(device, info.ScratchDataSizeInBytes, L"TLAS Scratch");
    Log("TLAS          : 最大{}個、{:.1f}KB（作業用 {:.1f}KB）", Culling::MaxObjects,
        static_cast<double>(info.ResultDataMaxSizeInBytes) / kilobyte,
        static_cast<double>(info.ScratchDataSizeInBytes) / kilobyte);

    const D3D12_SHADER_RESOURCE_VIEW_DESC view{
        .Format = DXGI_FORMAT_UNKNOWN,
        .ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        .RaytracingAccelerationStructure = {.Location = scene_->GetGPUVirtualAddress()},
    };
    device.Get()->CreateShaderResourceView(nullptr, &view, view_.Cpu()); // リソースは渡さず、番地だけを書く
}

RayScene::Instances RayScene::Write(UploadRing& uploads, const ObjectList& objects) const
{
    const auto instances = uploads.AllocateArray<D3D12_RAYTRACING_INSTANCE_DESC>(objects.Count());
    for (UINT i = 0; i < objects.Count(); ++i)
    {
        const ObjectConstants& object = objects.All()[i];
        D3D12_RAYTRACING_INSTANCE_DESC instance{
            .InstanceID = i, // 当たった物の番号。Objectsの何番目か
            .InstanceMask = 0xff,
            .InstanceContributionToHitGroupIndex =
                object.metallic > 0.5f && object.roughness < 0.45f ? MirrorHit : SurfaceHit,
            .AccelerationStructure = meshAddresses_[object.mesh],
        };
        SetTransform(instance, object.world);
        instances.cpu[i] = instance;
    }
    return {instances.gpu, objects.Count()};
}

void RayScene::Build(ID3D12GraphicsCommandList10* list, const Instances& instances) const
{
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{
        .DestAccelerationStructureData = scene_->GetGPUVirtualAddress(),
        .Inputs = SceneInputs(instances.count, instances.address),
        .ScratchAccelerationStructureData = sceneScratch_->GetGPUVirtualAddress(),
    };
    list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    BufferBarrier(list, scene_.Get(), BuildWrite, Trace);
}
