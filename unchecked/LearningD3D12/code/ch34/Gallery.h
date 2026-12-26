#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "GpuMemory.h"
#include "LinearMath.h"
#include "Mesh.h"
#include "ReleaseQueue.h"
#include "RenderQueue.h"
#include "ResidencyPlan.h"
#include "Texture.h"
#include "TextureLoader.h"

#include <windows.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// 場面の手前側にある、大きな絵が両側に並ぶ通路。絵は、近くにあるときだけVRAMに置く。
class Gallery
{
public:
    static constexpr int Count = 48;
    static constexpr UINT ThumbnailMip = 5; // 2048の5段下で、64×64

    Gallery(const Device& device, GpuMemory& memory, CommandQueue& queue, CommandContext& commands,
            DescriptorHeap& descriptors);

    // すべての絵を、一覧に加える。写っていて近い絵から、limitに収まる分だけ、大きい画像を使う。
    // cubeは、1辺が1の立方体。フレームごとに1回、GPUの枠が空いた後に呼ぶ。
    void AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection, const Float3& cameraPosition,
               UINT64 limit, ReleaseQueue& releases);

    // 読み込んだ絵をすべて手放し、読み直す。かかった時間を記録に残す。
    void Reload() { reloadRequested_ = true; }

    // 読む方法を切り替えて、読み直す。
    void ToggleLoader()
    {
        useDirectStorage_ = !useDirectStorage_;
        Reload();
    }

    // 直前のフレームで、大きい画像を使った絵と、写っていた絵の数。
    struct Usage
    {
        std::size_t sharp = 0;
        std::size_t visible = 0;
    };
    const Usage& LastUsage() const { return usage_; }

private:
    // 終わった読み込みを受け取り、次に読む物と手放す物を決める。
    void Update(std::span<const std::size_t> wanted, UINT64 limit, ReleaseQueue& releases);
    void Unload(std::size_t index, ReleaseQueue& releases);
    void CreateLoader();

    struct Picture
    {
        Float3 center;
        Texture thumbnail;              // 小さい画像。いつでも使える
        std::optional<Texture> texture; // 大きい画像。読み込みが終わったら入る
    };

    const Device& device_;
    GpuMemory& memory_;
    DescriptorHeap& descriptors_;
    std::vector<Picture> pictures_;
    std::vector<ResidencyState> states_; // pictures_と同じ順
    std::uint64_t frame_ = 0;
    Usage usage_;
    bool reloadRequested_ = false;
    bool useDirectStorage_ = true;   // 使いたい方法
    bool usesDirectStorage_ = false; // 今のloader_の方法

    // 続けて読んでいる間の記録。
    std::size_t loadingCount_ = 0;
    UINT64 loadedBytes_ = 0;
    std::chrono::steady_clock::time_point loadStart_;

    std::unique_ptr<TextureLoader> loader_; // 最後に宣言し、最初に止める
};
