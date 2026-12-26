#pragma once

// ゲームらしい確保と解放の並び（トレース）を作る。
// 乱数のシードを固定するので、何度実行しても同じトレースになる。

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace gmem::bench {

struct AllocationOp
{
    enum class Kind : std::uint8_t
    {
        Allocate,
        Deallocate,
    };

    Kind kind;
    std::uint32_t slot; // どのブロックか（0 〜 maxLive - 1）
    std::uint32_t size; // Allocate のときの大きさ
};

struct TraceDesc
{
    std::size_t operationCount = 100'000; // 確保と解放の合計回数（最後の後片付けを除く）
    std::size_t maxLive = 4096;           // 同時に生きているブロックの最大数
    std::uint32_t seed = 12345;
};

// ゲームでよく見られる大きさの分布：小さいものが大半で、ときどき大きいものが混ざる
inline std::uint32_t SampleGameLikeSize(std::mt19937& rng)
{
    const auto pick = std::uniform_int_distribution<int>(0, 99)(rng);
    auto between = [&rng](std::uint32_t low, std::uint32_t high) {
        return std::uniform_int_distribution<std::uint32_t>(low, high)(rng);
    };

    if (pick < 60)
    {
        return between(16, 64); // 60%：小さな構造体、ノード、文字列
    }
    if (pick < 90)
    {
        return between(65, 512); // 30%：コンポーネント、小さな配列
    }
    if (pick < 99)
    {
        return between(513, 4096); // 9%：バッファ、中くらいの配列
    }
    return between(4097, 65536); // 1%：大きな配列、一時的な作業領域
}

// 確保と解放がランダムに入り混じったトレースを作る。
// 最後に、生き残っているブロックをすべて解放する操作を付け加える。
inline std::vector<AllocationOp> MakeGameLikeTrace(const TraceDesc& desc = {})
{
    std::mt19937 rng(desc.seed);
    std::vector<AllocationOp> ops;
    ops.reserve(desc.operationCount + desc.maxLive);

    std::vector<std::uint32_t> freeSlots;
    std::vector<std::uint32_t> liveSlots;
    for (std::uint32_t slot = static_cast<std::uint32_t>(desc.maxLive); slot > 0; --slot)
    {
        freeSlots.push_back(slot - 1);
    }

    for (std::size_t i = 0; i < desc.operationCount; ++i)
    {
        // 生きているブロックが少ないうちは確保を多めにし、上限に近づくと解放だけにする
        const bool allocate = liveSlots.empty() ||
                              (!freeSlots.empty() && std::uniform_int_distribution<int>(0, 99)(rng) < 55);
        if (allocate)
        {
            const std::uint32_t slot = freeSlots.back();
            freeSlots.pop_back();
            liveSlots.push_back(slot);
            ops.push_back({AllocationOp::Kind::Allocate, slot, SampleGameLikeSize(rng)});
        }
        else
        {
            // 生きているブロックからランダムに選んで解放する（解放の順番はばらばら）
            const auto index = std::uniform_int_distribution<std::size_t>(0, liveSlots.size() - 1)(rng);
            const std::uint32_t slot = liveSlots[index];
            liveSlots[index] = liveSlots.back();
            liveSlots.pop_back();
            freeSlots.push_back(slot);
            ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
        }
    }

    for (const std::uint32_t slot : liveSlots)
    {
        ops.push_back({AllocationOp::Kind::Deallocate, slot, 0});
    }
    return ops;
}

// トレースの確保の大きさの合計（容量の見積もりに使う）
inline std::size_t TotalAllocatedBytes(const std::vector<AllocationOp>& ops)
{
    std::size_t total = 0;
    for (const AllocationOp& op : ops)
    {
        total += op.size;
    }
    return total;
}

} // namespace gmem::bench
