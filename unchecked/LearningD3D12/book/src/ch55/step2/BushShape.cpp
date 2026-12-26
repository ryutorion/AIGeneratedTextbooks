#include "BushShape.h"

#include "StructureBuffer.h"

using Microsoft::WRL::ComPtr;

BushShape::BushShape(const Device& device, CommandQueue& queue, CommandContext& commands, const GeometryPool& geometry,
                     UINT mesh)
{
    D3D12_RAYTRACING_GEOMETRY_DESC description = geometry.RayGeometry(mesh);
    // 不透明の印を外す。代わりに、同じ三角形で2回は聞かれない印を付ける。
    description.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{
        .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
        .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
        .NumDescs = 1,
        .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
        .pGeometryDescs = &description,
    };
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device.Get()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    structure_ = CreateStructureBuffer(device, info.ResultDataMaxSizeInBytes, L"Bush BLAS");
    const ComPtr<ID3D12Resource> scratch = CreateScratchBuffer(device, info.ScratchDataSizeInBytes, L"Bush Scratch");
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{
        .DestAccelerationStructureData = structure_->GetGPUVirtualAddress(),
        .Inputs = inputs,
        .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress(),
    };
    commands.Begin()->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    queue.Wait(queue.Execute(commands.End()));
}
