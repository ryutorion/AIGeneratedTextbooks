#include "BushShape.h"

#include "Barrier.h"
#include "Buffer.h"
#include "Log.h"
#include "OpacityMap.h"
#include "StructureBuffer.h"

#include <cstdint>
#include <span>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// 大きさを調べ、置き場所を作り、作らせる。作業用のメモリは、GPUが終わるまで、呼ぶ側が持っておく。
ComPtr<ID3D12Resource> Build(const Device& device, ID3D12GraphicsCommandList7* list,
                             const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs, const wchar_t* name,
                             std::vector<ComPtr<ID3D12Resource>>& scratches)
{
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
    device.Get()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    const ComPtr<ID3D12Resource> result = CreateStructureBuffer(device, info.ResultDataMaxSizeInBytes, name);
    scratches.push_back(CreateScratchBuffer(device, info.ScratchDataSizeInBytes, L"Bush Scratch"));
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{
        .DestAccelerationStructureData = result->GetGPUVirtualAddress(),
        .Inputs = inputs,
        .ScratchAccelerationStructureData = scratches.back()->GetGPUVirtualAddress(),
    };
    list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    Log("    {}: 最大{:.1f}KB", inputs.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL ? "BLAS" : "地図",
        static_cast<double>(info.ResultDataMaxSizeInBytes) / 1024.0);
    return result;
}

D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS BottomLevel(const D3D12_RAYTRACING_GEOMETRY_DESC& geometry)
{
    return {
        .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
        .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
        .NumDescs = 1,
        .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
        .pGeometryDescs = &geometry,
    };
}

// 四角形を分けた、2つの三角形。MakeBushと、角の順番まで合わせる。
constexpr std::array<UvTriangle, 2> LeafTriangles{{
    {{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}}},
    {{{0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}}},
}};
} // namespace

BushShape::BushShape(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                     const GeometryPool& geometry, UINT mesh, const Image& leaf)
{
    D3D12_RAYTRACING_GEOMETRY_DESC plain = geometry.RayGeometry(mesh);
    // 不透明の印を外す。代わりに、同じ三角形で2回は聞かれない印を付ける。
    plain.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;

    const auto send = [&](const auto& data, const wchar_t* name)
    { return CreateStaticBuffer(device, memory, queue, commands, std::as_bytes(std::span(data)), name); };

    // どの四角形も、同じ画像を貼っている。地図は2つだけ作り、番号で使い回す。
    std::vector<std::uint16_t> indices(plain.Triangles.IndexCount / 3);
    for (std::size_t i = 0; i < indices.size(); ++i)
    {
        indices[i] = static_cast<std::uint16_t>(i % LeafTriangles.size());
    }
    const GpuResource indexBuffer = send(indices, L"Opacity Indices");

    std::vector<ComPtr<ID3D12Resource>> scratches;
    Log("茂みの形      : 四角形{}枚", indices.size() / 2);
    structures_[NoMap] = Build(device, commands.Begin(), BottomLevel(plain), L"Bush BLAS", scratches);
    queue.Wait(queue.Execute(commands.End()));

    for (std::size_t i = 0; i < Levels.size(); ++i)
    {
        // 1. CPUで、地図を焼く。
        std::vector<std::byte> bits;
        std::vector<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC> descriptions;
        std::array<std::uint32_t, 4> counts{};
        for (const UvTriangle& triangle : LeafTriangles)
        {
            const OpacityMap map = BakeOpacity(leaf, triangle, Levels[i]);
            descriptions.push_back({
                .ByteOffset = static_cast<UINT>(bits.size()),
                .SubdivisionLevel = Levels[i],
                .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE,
            });
            bits.append_range(map.bits);
            for (std::size_t state = 0; state < counts.size(); ++state)
            {
                counts[state] += map.counts[state];
            }
        }
        const double all = static_cast<double>(counts[0]) + counts[1] + counts[2] + counts[3];
        Log("  細かさ{}     : 透明{:.1f}%、不透明{:.1f}%、不明{:.1f}%、元の値は{:.1f}KB", Levels[i], 100.0 * counts[0] / all,
            100.0 * counts[1] / all, 100.0 * (counts[2] + counts[3]) / all, static_cast<double>(bits.size()) / 1024.0);

        // 2. GPUに、地図の並び（OMM Array）を作らせる。
        const GpuResource input = send(bits, L"Opacity Bits");
        const GpuResource descriptionBuffer = send(descriptions, L"Opacity Descriptions");
        const D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY histogram{
            .Count = static_cast<UINT>(descriptions.size()),
            .SubdivisionLevel = Levels[i],
            .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE,
        };
        const D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC array{
            .NumOmmHistogramEntries = 1,
            .pOmmHistogram = &histogram,
            .InputBuffer = input->GetGPUVirtualAddress(),
            .PerOmmDescs = {descriptionBuffer->GetGPUVirtualAddress(), sizeof(descriptions[0])},
        };
        ID3D12GraphicsCommandList10* const list = commands.Begin();
        maps_[i] = Build(device, list,
                         {
                             .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY,
                             .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE,
                             .NumDescs = 1,
                             .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                             .pOpacityMicromapArrayDesc = &array,
                         },
                         L"Opacity Maps", scratches);
        BufferBarrier(list, maps_[i].Get(), BuildWrite, BuildRead);

        // 3. 三角形と地図を結び付けて、BLASを作らせる。
        const D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC linkage{
            .OpacityMicromapIndexBuffer = {indexBuffer->GetGPUVirtualAddress(), sizeof(std::uint16_t)},
            .OpacityMicromapIndexFormat = DXGI_FORMAT_R16_UINT,
            .OpacityMicromapArray = maps_[i]->GetGPUVirtualAddress(),
        };
        const D3D12_RAYTRACING_GEOMETRY_DESC mapped{
            .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES,
            .Flags = plain.Flags,
            .OmmTriangles = {.pTriangles = &plain.Triangles, .pOmmLinkage = &linkage},
        };
        structures_[i + 1] = Build(device, list, BottomLevel(mapped), L"Mapped Bush BLAS", scratches);
        queue.Wait(queue.Execute(commands.End()));
    }
}
