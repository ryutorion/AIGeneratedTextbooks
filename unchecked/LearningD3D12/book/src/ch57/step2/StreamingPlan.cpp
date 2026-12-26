#include "StreamingPlan.h"

#include <algorithm>
#include <cmath>
#include <functional>

float WantedMip(float distance, float pixelScale, float worldSize, std::uint32_t textureSize)
{
    const float screenSize = worldSize * pixelScale / std::max(distance, 0.01f); // 正面から見たときの、画面での幅
    return std::max(std::log2(static_cast<float>(textureSize) / screenSize), 0.0f);
}

StreamingPlan PlanStreaming(std::span<const StreamedTexture> textures, std::span<const std::uint32_t> tileCounts,
                            std::uint32_t capacity)
{
    struct Candidate
    {
        MipChange change;
        float blur = 0.0f; // この段がないと、何段分ぼけるか。0以下なら、なくても変わらない
    };
    std::vector<Candidate> candidates;
    std::uint32_t used = 0;
    for (std::size_t i = 0; i < textures.size(); ++i)
    {
        for (std::uint32_t mip = 0; mip < textures[i].baseMip; ++mip)
        {
            candidates.push_back({{i, mip}, static_cast<float>(mip + 1) - textures[i].wantedMip});
            used += mip >= textures[i].residentMip ? tileCounts[mip] : 0;
        }
    }
    std::ranges::stable_sort(candidates, std::greater{}, &Candidate::blur);

    // ぼけの大きい段から、入るところまで選ぶ。同じ絵では粗い段が必ず先に来るので、選んだ段は途中で途切れない。
    std::vector<std::uint32_t> targets(textures.size());
    std::ranges::transform(textures, targets.begin(), &StreamedTexture::baseMip);
    std::uint32_t chosen = 0;
    std::size_t chosenCount = 0;
    for (; chosenCount < candidates.size() && candidates[chosenCount].blur > 0.0f; ++chosenCount)
    {
        const MipChange& change = candidates[chosenCount].change;
        if (chosen + tileCounts[change.mip] > capacity)
        {
            break;
        }
        chosen += tileCounts[change.mip];
        targets[change.texture] = change.mip;
    }

    StreamingPlan plan;
    for (std::size_t i = 0; i < textures.size(); ++i)
    {
        if (textures[i].isLoading && textures[i].residentMip < targets[i])
        {
            plan.cancel.push_back(i);
        }
    }

    // 外してよい段を、いらない順に見ていく。場所が要るまでは、外さずに残す。
    std::size_t victim = candidates.size();
    const auto makeRoom = [&](std::uint32_t tileCount)
    {
        while (used + tileCount > capacity && victim > chosenCount)
        {
            const MipChange& change = candidates[--victim].change;
            const StreamedTexture& texture = textures[change.texture];
            if (change.mip >= texture.residentMip && !texture.isLoading) // 書き込んでいる途中の場所は、返せない
            {
                used -= tileCounts[change.mip];
                plan.evict.push_back(change);
            }
        }
        return used + tileCount <= capacity;
    };
    makeRoom(0); // 上限が下がったときは、何も読まなくても減らす
    for (std::size_t i = 0; i < chosenCount; ++i)
    {
        const MipChange& change = candidates[i].change;
        const StreamedTexture& texture = textures[change.texture];
        if (change.mip + 1 == texture.residentMip && !texture.isLoading && !texture.isReleasing &&
            makeRoom(tileCounts[change.mip]))
        {
            used += tileCounts[change.mip];
            plan.load.push_back(change);
        }
    }
    return plan;
}
