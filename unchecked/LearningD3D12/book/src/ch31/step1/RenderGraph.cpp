#include "RenderGraph.h"

#include <algorithm>
#include <utility>

void RenderGraph::Clear()
{
    textures_.clear();
    outside_.clear();
    keep_.clear();
    passes_.clear();
    accesses_.clear();
    barriers_.clear();
    lists_.clear();
    startList_ = false;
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
    passes_.push_back({name, std::move(record), std::exchange(startList_, false)});
    for (const Access& access : accesses)
    {
        accesses_.push_back({pass, access.texture.index, access.use});
    }
}

void RenderGraph::Compile(GpuTimer& timer)
{
    const std::vector<bool> needed = FindNeededPasses(keep_, accesses_, static_cast<std::uint32_t>(passes_.size()));

    // 省いた分だけ、番号を詰める。
    std::vector<std::uint32_t> numbers(passes_.size());
    std::vector<Pass> remaining;
    bool startsList = false;
    for (std::size_t i = 0; i < passes_.size(); ++i)
    {
        numbers[i] = static_cast<std::uint32_t>(remaining.size());
        startsList |= passes_[i].startsList; // 省いたパスの印は、次に残るパスへ移す
        if (needed[i])
        {
            remaining.push_back(std::move(passes_[i]));
            remaining.back().startsList = std::exchange(startsList, false);
        }
    }
    passes_ = std::move(remaining);
    std::erase_if(accesses_, [&needed](const TextureAccess& access) { return !needed[access.pass]; });
    for (TextureAccess& access : accesses_)
    {
        access.pass = numbers[access.pass];
    }

    barriers_ = PlanBarriers(outside_, accesses_, static_cast<std::uint32_t>(passes_.size()));

    // コマンドリストと、時間を測る区間に分ける。
    frameScope_ = timer.Reserve("フレーム");
    lists_.emplace_back();
    for (std::uint32_t i = 0; i < passes_.size(); ++i)
    {
        if (passes_[i].startsList && !lists_.back().empty())
        {
            lists_.emplace_back();
        }
        std::vector<Section>& sections = lists_.back();
        if (sections.empty() || passes_[sections.back().first].name != passes_[i].name)
        {
            sections.push_back({i, i, timer.Reserve(passes_[i].name)});
        }
        sections.back().last = i + 1;
    }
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

void RenderGraph::Record(std::size_t index, ID3D12GraphicsCommandList10* list, const GpuTimer& timer) const
{
    if (index == 0)
    {
        timer.Begin(list, frameScope_);
    }
    for (const Section& section : lists_[index])
    {
        timer.Begin(list, section.scope);
        for (std::uint32_t i = section.first; i < section.last; ++i)
        {
            RecordBarriers(list, i);
            passes_[i].record(list);
        }
        timer.End(list, section.scope);
    }
    if (index + 1 == lists_.size())
    {
        RecordBarriers(list, static_cast<std::uint32_t>(passes_.size()));
        timer.End(list, frameScope_);
        timer.EndFrame(list);
    }
}
