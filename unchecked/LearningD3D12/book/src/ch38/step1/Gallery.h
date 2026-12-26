#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "LinearMath.h"
#include "Mesh.h"
#include "ReleaseQueue.h"
#include "RenderQueue.h"
#include "StreamingPlan.h"
#include "StreamingTexture.h"
#include "TextureLoader.h"
#include "TilePool.h"

#include <windows.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <vector>

// 場面の手前側にある、大きな絵が両側に並ぶ通路。絵は、画面での大きさに合う段だけをVRAMに置く。
class Gallery
{
public:
    static constexpr int Count = 48;
    static constexpr UINT PoolTileCount = 1024; // 64KBずつで、合わせて64MB

    Gallery(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors);

    // すべての絵を、一覧に加える。段の付け外しも進める。フレームごとに1回、GPUの枠が空いた後に呼ぶ。
    // cubeは、1辺が1の立方体。pixelScaleは、距離1にある長さ1の物が、画面で何画素になるか。
    // tileLimitは、絵に使ってよいタイルの数。
    void AddTo(RenderQueue& queue, const Mesh& cube, const Float4x4& viewProjection, const Float3& cameraPosition,
               float pixelScale, UINT tileLimit, ReleaseQueue& releases);

    // 読み込んだ絵をすべて手放し、読み直す。かかった時間を記録に残す。
    void Reload() { reloadRequested_ = true; }

    // 読む方法を、次の物に切り替えて、読み直す。
    void NextLoader();

    // 絵に、置いてある段の色を付けるかどうか。赤が段0、緑が段1、青が段2。
    void ToggleMipColors() { showsMips_ = !showsMips_; }

    // 使っているタイルの数と、読み込みを待っている絵の数。
    struct Usage
    {
        UINT tiles = 0;
        std::size_t loading = 0;
    };
    const Usage& LastUsage() const { return usage_; }

private:
    // 終わった読み込みを受け取り、次に読む段と手放す段を決める。
    void Update(UINT tileLimit, ReleaseQueue& releases);
    void FinishReload(ReleaseQueue& releases);
    void Unload(std::size_t index, UINT mip, ReleaseQueue& releases);
    void CreateLoader();

    struct Picture
    {
        Float3 center;
        StreamingTexture texture;
        UINT visibleMip = 0;       // シェーダーに見せている、いちばん細かい段
        UINT64 reusableFrame = 0; // このフレームになれば、外した段をGPUは読んでいない
    };

    const Device& device_;
    TilePool pool_;
    CommandQueue tileQueue_; // タイルをつなぐ。描画のキューで行うと、前のフレームの完了を待ってしまう
    std::vector<Picture> pictures_;
    std::vector<StreamedTexture> states_; // pictures_と同じ順
    std::vector<UINT> tileCounts_;        // 段ごとのタイルの数。どの絵も同じ大きさなので、1組でよい
    UINT baseTileCount_ = 0;              // いつも置いておく段の、合計
    UINT64 frame_ = 0;
    Usage usage_;
    bool showsMips_ = false;
    bool reloadRequested_ = false;
    std::size_t loadMethod_ = 0;     // 使いたい方法。Gallery.cppの表の番号
    std::size_t usedLoadMethod_ = 0; // 今のloader_の方法

    // 読み直しの記録。
    bool isReloading_ = false;
    UINT loadedTiles_ = 0;
    std::chrono::steady_clock::time_point loadStart_;

    std::unique_ptr<TextureLoader> loader_; // 最後に宣言し、最初に止める
};
