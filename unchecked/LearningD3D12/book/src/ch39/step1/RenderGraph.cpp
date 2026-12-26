#include "RenderGraph.h"

#include "Markers.h"
#include "Text.h"
#include "Log.h"
#include "MemoryPlan.h"

#include <algorithm>
#include <functional>
#include <stdexcept>
#include <utility>

void RenderGraph::Clear()
{
    textures_.clear();
    transient_.clear();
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
    transient_.push_back(nullptr);
    outside_.push_back(outside);
    keep_.push_back(keep);
    return {static_cast<std::uint32_t>(textures_.size() - 1)};
}

RenderGraph::TextureId RenderGraph::Use(RenderTexture& texture)
{
    const TextureId id = Import(texture.Get(), Unused);
    transient_.back() = &texture;
    return id;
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

void RenderGraph::PlaceTextures(const Device& device)
{
    // 省くパスも数に入れる。そうすれば、機能を切り替えても置き場所が変わらない。
    std::vector<MemoryRequest> requests;
    std::vector<std::uint32_t> ids; // requestsと同じ順
    for (std::uint32_t id = 0; id < transient_.size(); ++id)
    {
        if (!transient_[id])
        {
            continue;
        }
        const D3D12_RESOURCE_ALLOCATION_INFO& info = transient_[id]->AllocationInfo();
        MemoryRequest request{.size = info.SizeInBytes, .alignment = info.Alignment, .firstPass = UINT32_MAX};
        for (const TextureAccess& access : accesses_)
        {
            if (access.texture == id)
            {
                request.firstPass = std::min(request.firstPass, access.pass);
                request.lastPass = std::max(request.lastPass, access.pass);
            }
        }
        requests.push_back(request);
        ids.push_back(id);
    }
    MemoryPlan plan = PlanMemory(requests);

    if (std::ranges::all_of(ids, [this](std::uint32_t id) { return textures_[id] != nullptr; }))
    {
        if (plan.offsets != offsets_)
        {
            throw std::logic_error("テクスチャを使う時期が変わりました。RenderTextureを作り直してください");
        }
        return;
    }

    for (const std::uint32_t id : ids)
    {
        transient_[id]->Remove(); // ヒープより先に手放す
    }
    heap_.Reset();
    const D3D12_HEAP_DESC desc{
        .SizeInBytes = plan.size,
        .Properties = {.Type = D3D12_HEAP_TYPE_DEFAULT},
        .Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT,
        .Flags = D3D12_HEAP_FLAG_CREATE_NOT_ZEROED,
    };
    device.Check(device.Get()->CreateHeap(&desc, IID_PPV_ARGS(&heap_)), "CreateHeap");
    device.Check(heap_->SetName(L"Render Texture Memory"), "ID3D12Heap::SetName");
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        transient_[ids[i]]->Place(device, heap_.Get(), plan.offsets[i]);
        textures_[ids[i]] = transient_[ids[i]]->Get();
        total += requests[i].size;
    }
    offsets_ = std::move(plan.offsets);

    constexpr double megabyte = 1024.0 * 1024.0;
    Log("描くテクスチャ: {}枚、{:.1f}MBのところを{:.1f}MBに配置", ids.size(), static_cast<double>(total) / megabyte,
        static_cast<double>(plan.size) / megabyte);
}

void RenderGraph::Compile(const Device& device, GpuTimer& timer)
{
    PlaceTextures(device);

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
    // 手放すバリアと、使い始めるバリアを、別々の命令にする。同じメモリを使うことがあり、順番が要る。
    std::vector<D3D12_TEXTURE_BARRIER> releases;
    std::vector<D3D12_TEXTURE_BARRIER> others;
    for (const PlannedBarrier& planned : std::ranges::equal_range(barriers_, pass, {}, &PlannedBarrier::pass))
    {
        const bool isRelease = planned.after.layout == Unused.layout;
        (isRelease ? releases : others)
            .push_back(MakeTextureBarrier(textures_[planned.texture], planned.before, planned.after));
    }
    for (const std::vector<D3D12_TEXTURE_BARRIER>& barriers : {std::cref(releases), std::cref(others)})
    {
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
}

void RenderGraph::Record(std::size_t index, ID3D12GraphicsCommandList10* list, const GpuTimer& timer) const
{
    if (index == 0)
    {
        timer.Begin(list, frameScope_);
    }
    for (const Section& section : lists_[index])
    {
        const std::string_view name = passes_[section.first].name;
        PIXScopedEvent(list, PIX_COLOR_INDEX(static_cast<BYTE>(section.scope)), L"%ls", ToUtf16(name).c_str());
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
