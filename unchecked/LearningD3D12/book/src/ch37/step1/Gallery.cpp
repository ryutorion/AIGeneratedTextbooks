#include "Gallery.h"

#include "DirectStorageLoader.h"
#include "Files.h"
#include "Log.h"
#include "ReadFileLoader.h"
#include "TextureFile.h"
#include "TextureUpload.h"
#include "Visibility.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <utility>

namespace
{
constexpr std::size_t LoaderThreadCount = 4;

struct LoadMethod
{
    bool useDirectStorage = false;
    Compression compression = Compression::None;
    Decompressor decompressor = Decompressor::Gpu;
};
constexpr std::array LoadMethods{
    LoadMethod{true, Compression::GDeflate, Decompressor::Gpu}, // 起動したときの方法
    LoadMethod{true, Compression::GDeflate, Decompressor::Cpu},
    LoadMethod{true, Compression::Zstd, Decompressor::Gpu},
    LoadMethod{true, Compression::Zstd, Decompressor::Cpu},
    LoadMethod{true, Compression::ZstdShuffled, Decompressor::Gpu},
    LoadMethod{true, Compression::ZstdShuffled, Decompressor::Cpu},
    LoadMethod{true, Compression::None},
    LoadMethod{false},
};

// ビルドのときに作った絵。EXEはcode/章/bin/構成にあるので、3つ上がcodeになる。
std::filesystem::path PicturePath(int number)
{
    return ExecutableFolder() / L"../../../pictures" / std::format(L"{:02}.bc7", number);
}
} // namespace

Gallery::Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
                 DescriptorHeap& descriptors)
    : device_(device), memory_(memory), descriptors_(descriptors), states_(Count)
{
    pictures_.reserve(Count);
    for (int i = 0; i < Count; ++i)
    {
        // 左の端から右へ、3ごとに、向かい合わせで2枚ずつ並べる。
        const float x = -34.5f + static_cast<float>(i / 2) * 3.0f;
        const float z = i % 2 == 0 ? -27.0f : -33.0f;
        GpuResource thumbnail = LoadTextureFile(device, memory, queue, commands, PicturePath(i), ThumbnailMip);
        pictures_.push_back({{x, 1.6f, z}, Texture(device, descriptors, std::move(thumbnail)), std::nullopt});
        states_[static_cast<std::size_t>(i)].size = TextureFile(PicturePath(i)).Info().fileSize;
    }
    CreateLoader();
}

void Gallery::CreateLoader()
{
    loader_.reset(); // 2つの係が、同時にバッファーを持たないようにする
    usedLoadMethod_ = loadMethod_;
    const LoadMethod& method = LoadMethods[loadMethod_];
    if (method.useDirectStorage)
    {
        loader_ = std::make_unique<DirectStorageLoader>(device_, memory_, method.compression, method.decompressor);
    }
    else
    {
        loader_ = std::make_unique<ReadFileLoader>(device_, memory_, LoaderThreadCount);
    }
    for (int i = 0; i < Count; ++i)
    {
        loader_->Add(PicturePath(i));
    }
}

void Gallery::NextLoader()
{
    loadMethod_ = (loadMethod_ + 1) % LoadMethods.size();
    Reload();
}

void Gallery::Unload(std::size_t index, ReleaseQueue& releases)
{
    releases.Retire(std::move(*pictures_[index].texture)); // GPUが使い終わってから壊す
    pictures_[index].texture.reset();
    states_[index].isResident = false;
}

void Gallery::Update(std::span<const std::size_t> wanted, UINT64 limit, ReleaseQueue& releases)
{
    ++frame_;
    for (TextureLoader::Result& result : loader_->TakeFinished())
    {
        pictures_[result.index].texture.emplace(device_, descriptors_, std::move(result.texture));
        states_[result.index].lastUsed = frame_;
        loadedBytes_ += states_[result.index].size;
        if (--loadingCount_ == 0)
        {
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - loadStart_).count();
            const double megabytes = static_cast<double>(loadedBytes_) / (1024.0 * 1024.0);
            Log("絵の読み込み  : {}、{:.0f}MB、{:.0f}ミリ秒 (毎秒 {:.0f}MB)", loader_->Name(), megabytes,
                seconds * 1000.0, megabytes / seconds);
        }
    }
    if (reloadRequested_ && loadingCount_ == 0)
    {
        reloadRequested_ = false;
        for (std::size_t i = 0; i < pictures_.size(); ++i)
        {
            if (states_[i].isResident)
            {
                Unload(i, releases);
            }
        }
        if (usedLoadMethod_ != loadMethod_)
        {
            CreateLoader();
        }
    }

    // 予算のうち、絵のほかが使っている分は減らせない。1割は、急な変化に備えて空けておく。
    UINT64 resident = 0;
    for (const ResidencyState& state : states_)
    {
        resident += state.isResident ? state.size : 0;
    }
    const Device::VideoMemory memory = device_.QueryVideoMemory();
    const UINT64 others = memory.usage - std::min(memory.usage, resident);
    const UINT64 target = memory.budget / 10 * 9;
    limit = std::min(limit, target - std::min(target, others));

    const ResidencyPlan plan = PlanResidency(states_, wanted, limit, frame_);
    for (const std::size_t index : plan.evict)
    {
        Unload(index, releases);
    }
    for (const std::size_t index : plan.load)
    {
        if (loadingCount_++ == 0)
        {
            loadStart_ = std::chrono::steady_clock::now();
            loadedBytes_ = 0;
        }
        states_[index].isResident = true;
        states_[index].lastUsed = UINT64_MAX; // 読み込みが終わるまで、手放さない
        loader_->Request(index);
    }
}

void Gallery::AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection,
                    const Float3& cameraPosition, UINT64 limit, ReleaseQueue& releases)
{
    constexpr float radius = 1.75f; // 絵を囲む球
    std::vector<std::size_t> visible;
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        if (IsSphereVisible(viewProjection, pictures_[i].center, radius))
        {
            visible.push_back(i);
        }
    }
    std::ranges::sort(visible, {}, [&](std::size_t i) { return Length(pictures_[i].center - cameraPosition); });
    Update(visible, limit, releases);

    // 写っていない絵も、影は落とす。色は見えないので、小さい画像でよい。
    std::vector<bool> isSharp(pictures_.size(), false);
    usage_ = {.visible = visible.size()};
    for (const std::size_t i : visible)
    {
        if (pictures_[i].texture)
        {
            isSharp[i] = true;
            states_[i].lastUsed = frame_;
            ++usage_.sharp;
        }
    }
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        const Picture& picture = pictures_[i];
        queue.Add(cube, isSharp[i] ? picture.texture->View() : picture.thumbnail.View(),
                  {.world = Scaling({2.4f, 2.4f, 0.1f}) * Translation(picture.center), .roughness = 0.6f});
    }
}
