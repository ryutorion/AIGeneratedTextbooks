#include "Gallery.h"

#include "DirectStorageLoader.h"
#include "Files.h"
#include "FrameRing.h"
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
#include <numeric>
#include <optional>
#include <utility>

namespace
{
constexpr std::size_t LoaderThreadCount = 4;
constexpr std::size_t MaxLoading = 8; // 同時に読む数。多いと、急に要るようになった段が、後ろに並んでしまう
constexpr float PictureSize = 2.4f;        // 場面の中での、縦と横の長さ
constexpr std::uint32_t TextureSize = 2048; // 画像の、縦と横の画素数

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

Gallery::Gallery(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors)
    : device_(device), pool_(device, PoolTileCount, L"Picture Tiles"),
      tileQueue_(device, D3D12_COMMAND_LIST_TYPE_COPY, L"Tile Queue")
{
    pictures_.reserve(Count);
    for (int i = 0; i < Count; ++i)
    {
        const TextureFile file(PicturePath(i));
        const TextureInfo& info = file.Info();
        // 256KBに収まる小さい段は、まとめて圧縮してある。そこから先を、いつも置いておく。
        const UINT baseMip = SplitTexture(info, TextureChunkSize).back().firstMip;
        // 左の端から右へ、3ごとに、向かい合わせで2枚ずつ並べる。
        const float x = -34.5f + static_cast<float>(i / 2) * 3.0f;
        const float z = i % 2 == 0 ? -27.0f : -33.0f;
        Picture& picture = pictures_.emplace_back(
            Picture{{x, 1.6f, z}, StreamingTexture(device, descriptors, info, baseMip, L"Picture"), baseMip});
        states_.push_back({.residentMip = baseMip, .baseMip = baseMip});

        const UINT tileCount = picture.texture.TileCount(baseMip);
        picture.texture.Map(queue, pool_, baseMip, pool_.Allocate(tileCount).value()); // 同じキューなので、順に行われる
        UploadTextureFile(device, queue, commands, file, baseMip, picture.texture.Get());
        picture.texture.ShowFrom(baseMip);
        baseTileCount_ += tileCount;
    }
    for (UINT mip = 0; mip < states_[0].baseMip; ++mip)
    {
        tileCounts_.push_back(pictures_[0].texture.TileCount(mip));
    }
    Log("絵のタイル    : 1枚に{}個と{}個、置き場は{}個", std::accumulate(tileCounts_.begin(), tileCounts_.end(), 0u),
        baseTileCount_ / Count, pool_.Capacity());
    CreateLoader();
}

void Gallery::CreateLoader()
{
    loader_.reset(); // 2つの係が、同時にバッファーを持たないようにする
    usedLoadMethod_ = loadMethod_;
    const LoadMethod& method = LoadMethods[loadMethod_];
    if (method.useDirectStorage)
    {
        loader_ = std::make_unique<DirectStorageLoader>(device_, method.compression, method.decompressor);
    }
    else
    {
        loader_ = std::make_unique<ReadFileLoader>(device_, LoaderThreadCount);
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

void Gallery::Unload(std::size_t index, UINT mip, ReleaseQueue& releases)
{
    Picture& picture = pictures_[index];
    if (picture.visibleMip <= mip)
    {
        picture.visibleMip = mip + 1;
        releases.Retire(picture.texture.ShowFrom(mip + 1));
        picture.reusableFrame = frame_ + FrameRing::Count; // 前のフレームが、まだこの段を読んでいる
    }
    releases.Retire(picture.texture.Unmap(mip)); // GPUが使い終わってから、ほかの段に貸す
    states_[index].residentMip = mip + 1;
}

// すべての絵を、小さい段だけに戻す。読み込みが終わっているときに呼ぶ。
void Gallery::FinishReload(ReleaseQueue& releases)
{
    reloadRequested_ = false;
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        while (states_[i].residentMip < states_[i].baseMip)
        {
            Unload(i, states_[i].residentMip, releases);
        }
    }
    if (usedLoadMethod_ != loadMethod_)
    {
        CreateLoader();
    }
    isReloading_ = true;
    loadedTiles_ = 0;
    loadStart_ = std::chrono::steady_clock::now();
}

void Gallery::Update(UINT tileLimit, ReleaseQueue& releases)
{
    ++frame_;
    for (const auto& [index, isCancelled] : loader_->TakeFinished())
    {
        StreamedTexture& state = states_[index];
        state.isLoading = false;
        --usage_.loading;
        if (isCancelled)
        {
            Unload(index, state.residentMip, releases);
            continue;
        }
        loadedTiles_ += tileCounts_[state.residentMip];
        pictures_[index].visibleMip = state.residentMip;
        releases.Retire(pictures_[index].texture.ShowFrom(state.residentMip));
    }
    if (reloadRequested_ && usage_.loading == 0)
    {
        FinishReload(releases);
    }

    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        states_[i].isReleasing = frame_ < pictures_[i].reusableFrame;
    }
    const UINT capacity = std::min(tileLimit, pool_.Capacity());
    const StreamingPlan plan = PlanStreaming(states_, tileCounts_, capacity - std::min(capacity, baseTileCount_));
    for (const std::size_t index : plan.cancel)
    {
        loader_->Cancel(index);
    }
    for (const auto& [index, mip] : plan.evict)
    {
        Unload(index, mip, releases);
    }
    if (isReloading_ && usage_.loading == 0 && plan.load.empty() &&
        std::ranges::none_of(states_, &StreamedTexture::isReleasing))
    {
        isReloading_ = false;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - loadStart_).count();
        Log("絵の読み込み  : {}、{:.1f}MB、{:.0f}ミリ秒", loader_->Name(), static_cast<double>(loadedTiles_) / 16.0,
            seconds * 1000.0);
    }
    if (reloadRequested_)
    {
        return; // 読み込み中の物が終わるまで、新しく頼まない
    }

    std::vector<TextureLoader::Job> jobs;
    for (const auto& [index, mip] : plan.load)
    {
        if (usage_.loading == MaxLoading)
        {
            break;
        }
        std::optional<TileSet> tiles = pool_.Allocate(tileCounts_[mip]);
        if (!tiles)
        {
            break; // 外した段を、まだGPUが使っている。次のフレームで試す
        }
        pictures_[index].texture.Map(tileQueue_, pool_, mip, std::move(*tiles));
        states_[index].residentMip = mip;
        states_[index].isLoading = true;
        ++usage_.loading;
        jobs.push_back({.index = index, .firstMip = mip, .texture = pictures_[index].texture.Get()});
    }
    if (!jobs.empty())
    {
        const UINT64 mapped = tileQueue_.Signal(); // ここまでの分がつながったら付く印
        for (TextureLoader::Job& job : jobs)
        {
            job.fence = tileQueue_.Fence();
            job.fenceValue = mapped;
            loader_->Request(job);
        }
        loader_->Submit();
    }
    usage_.tiles = pool_.Capacity() - pool_.FreeCount();
}

void Gallery::AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection, const Float3& cameraPosition,
                    float pixelScale, UINT tileLimit, ReleaseQueue& releases)
{
    constexpr float radius = 1.75f; // 絵を囲む球
    constexpr float half = PictureSize / 2.0f;
    for (std::size_t i = 0; i < pictures_.size(); ++i)
    {
        const Float3& center = pictures_[i].center;
        // 絵の中で、いちばん近い所との距離。そこに合わせれば、ほかの所には十分な段になる。
        const Float3 nearest{std::clamp(cameraPosition.x, center.x - half, center.x + half),
                             std::clamp(cameraPosition.y, center.y - half, center.y + half), center.z};
        states_[i].wantedMip = IsSphereVisible(viewProjection, center, radius)
                                   ? WantedMip(Length(nearest - cameraPosition), pixelScale, PictureSize, TextureSize)
                                   : StreamedTexture::Unused;
    }
    Update(tileLimit, releases);

    constexpr Float4 white{1.0f, 1.0f, 1.0f, 1.0f};
    constexpr std::array mipColors{Float4{1.0f, 0.2f, 0.2f, 1.0f}, Float4{0.2f, 1.0f, 0.2f, 1.0f},
                                   Float4{0.3f, 0.4f, 1.0f, 1.0f}};
    for (const Picture& picture : pictures_)
    {
        const bool isColored = showsMips_ && picture.visibleMip < mipColors.size();
        queue.Add(cube, picture.texture.View(),
                  {.world = Scaling({PictureSize, PictureSize, 0.1f}) * Translation(picture.center),
                   .color = isColored ? mipColors[picture.visibleMip] : white,
                   .roughness = 0.6f});
    }
}
