#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// 何をVRAMに置き、何を追い出すかを決める。GPUには触らない。

struct ResidencyState
{
    std::uint64_t size = 0;
    std::uint64_t lastUsed = 0; // 最後に使ったフレーム
    bool isResident = false;    // 読み込んでいる途中も、trueとする
};

struct ResidencyPlan
{
    std::vector<std::size_t> evict; // 追い出す番号
    std::vector<std::size_t> load;  // 読み込む番号
};

// wantedは、使いたい物の番号を、大事な順に並べたもの。合計がlimitに収まるところまでを使う。
// すでにある物は、場所が要るときだけ、長く使っていない順に追い出す。
// finishedFrameより後のフレームで使った物は、GPUが使っているかもしれないので、追い出さない。
ResidencyPlan PlanResidency(std::span<const ResidencyState> states, std::span<const std::size_t> wanted,
                            std::uint64_t limit, std::uint64_t finishedFrame);
