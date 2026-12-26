#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// どの絵の、どの段をVRAMに置くかを決める。GPUには触らない。段の番号は、小さいほど細かい。

// 画面の1画素に、画像の1画素が当たる段。小数は、2つの段の間を表す。0より細かい段はないので、0が下限。
// pixelScaleは、距離1にある長さ1の物が、画面で何画素になるか。worldSizeは、画像を貼った面の幅。
float WantedMip(float distance, float pixelScale, float worldSize, std::uint32_t textureSize);

struct StreamedTexture
{
    static constexpr float Unused = 1000.0f;

    float wantedMip = Unused;      // 写っていなければUnused
    std::uint32_t residentMip = 0; // 置いてある、いちばん細かい段。読み込んでいる途中の段も数える
    std::uint32_t baseMip = 0;     // この段から先は、いつも置いておく
    bool isLoading = false;        // residentMipを読み込んでいる途中
    bool isReleasing = false;      // 外した段を、まだGPUが読んでいるかもしれない。次の段は読めない
};

struct MipChange
{
    std::size_t texture = 0;
    std::uint32_t mip = 0;

    bool operator==(const MipChange&) const = default;
};

struct StreamingPlan
{
    std::vector<MipChange> evict;    // 外す段。同じ絵では、細かい順
    std::vector<MipChange> load;     // 読む段。大事な順
    std::vector<std::size_t> cancel; // 読み込みを取り消す絵
};

// tileCountsは、段ごとのタイルの数で、どの絵も同じとする。capacityは、baseMipより細かい段に使えるタイルの数。
// 足りないときは、「ないと何段分ぼけるか」が大きい段から選ぶ。1つの絵は、粗い段から1つずつ読む。
StreamingPlan PlanStreaming(std::span<const StreamedTexture> textures, std::span<const std::uint32_t> tileCounts,
                            std::uint32_t capacity);
