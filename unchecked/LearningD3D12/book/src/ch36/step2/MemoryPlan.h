#pragma once

#include <cstdint>
#include <span>
#include <vector>

// 使う時期が重ならない物に、同じメモリを使わせる計画を立てる。GPUには触らない。

struct MemoryRequest
{
    std::uint64_t size = 0;
    std::uint64_t alignment = 1;
    std::uint32_t firstPass = 0; // 使い始めるパス
    std::uint32_t lastPass = 0;  // 最後に使うパス
};

struct MemoryPlan
{
    std::vector<std::uint64_t> offsets; // requestsと同じ順
    std::uint64_t size = 0;             // 全体で要る大きさ
};

MemoryPlan PlanMemory(std::span<const MemoryRequest> requests);
