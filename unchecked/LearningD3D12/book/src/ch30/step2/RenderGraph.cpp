#include "RenderGraph.h"

#include <algorithm>
#include <optional>
#include <utility>

void RenderGraph::Clear()
{
    textures_.clear();
    outside_.clear();
    keep_.clear();
    passes_.clear();
    accesses_.clear();
    barriers_.clear();
}

RenderGraph::TextureId RenderGraph::Import(ID3D12Resource* texture, const ResourceUse& outside, bool keep)
{
    textures_.push_back(texture);
    outside_.push_back(outside);
    keep_.push_back(keep);
    return {static_cast<std::uint32_t>(textures_.size() - 1)};
}

void RenderGraph::AddPass(std::string_view name, std::initializer_list<Access> accesses, RecordFunction record)
{
    const std::uint32_t pass = static_cast<std::uint32_t>(passes_.size());
    passes_.push_back({name, std::move(record)});
    for (const Access& access : accesses)
    {
        accesses_.push_back({pass, access.texture.index, access.use});
    }
}

void RenderGraph::Compile()
{
    const std::vector<bool> needed = FindNeededPasses(keep_, accesses_, static_cast<std::uint32_t>(passes_.size()));

    // 省いた分だけ、番号を詰める。
    std::vector<std::uint32_t> numbers(passes_.size());
    std::vector<Pass> remaining;
    for (std::size_t i = 0; i < passes_.size(); ++i)
    {
        numbers[i] = static_cast<std::uint32_t>(remaining.size());
        if (needed[i])
        {
            remaining.push_back(std::move(passes_[i]));
        }
    }
    passes_ = std::move(remaining);
    std::erase_if(accesses_, [&needed](const TextureAccess& access) { return !needed[access.pass]; });
    for (TextureAccess& access : accesses_)
    {
        access.pass = numbers[access.pass];
    }

    barriers_ = PlanBarriers(outside_, accesses_, static_cast<std::uint32_t>(passes_.size()));
}

void RenderGraph::RecordBarriers(ID3D12GraphicsCommandList10* list, std::uint32_t pass) const
{
    std::vector<D3D12_TEXTURE_BARRIER> barriers;
    for (const PlannedBarrier& planned : std::ranges::equal_range(barriers_, pass, {}, &PlannedBarrier::pass))
    {
        barriers.push_back(MakeTextureBarrier(textures_[planned.texture], planned.before, planned.after));
    }
    if (!barriers.empty())
    {
        const D3D12_BARRIER_GROUP group{
            .Type = D3D12_BARRIER_TYPE_TEXTURE,
            .NumBarriers = static_cast<UINT32>(barriers.size()),
            .pTextureBarriers = barriers.data(),
        };
        list->Barrier(1, &group);
    }
}

void RenderGraph::Record(ID3D12GraphicsCommandList10* list, GpuTimer& timer) const
{
    std::optional<GpuTimer::Scope> time;
    std::string_view name;
    for (std::uint32_t i = 0; i < passes_.size(); ++i)
    {
        if (!time || passes_[i].name != name)
        {
            time.reset(); // 前の区間を閉じてから、次を始める
            name = passes_[i].name;
            time.emplace(timer, list, name);
        }
        RecordBarriers(list, i);
        passes_[i].record(list);
    }
    time.reset();
    RecordBarriers(list, static_cast<std::uint32_t>(passes_.size()));
}
