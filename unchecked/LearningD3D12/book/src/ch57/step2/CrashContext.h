#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// GPUが止まったときに知りたい、アプリの状態。個人に関する情報は入れない。
struct CrashContext
{
    std::uint64_t frame = 0;
    double seconds = 0.0; // 起動してからの時間
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::array<float, 3> camera{};
    bool asyncCompute = false;
    std::uint32_t gpuLoad = 0;
    std::uint64_t vramUsage = 0; // バイト
};

// 毎フレーム呼ぶ。どのスレッドから呼んでもよい。
void UpdateCrashContext(const CrashContext& context);

// 最後にUpdateCrashContextへ渡された値。
CrashContext LatestCrashContext();

// ダンプに入れる文字。JSONの形で返す。executableは、EXEを見分けるための番号。
std::string DescribeContext(const CrashContext& context, std::string_view executable);

// EXEを見分けるための番号。シンボルサーバーがEXEを探すときと同じ、作成時刻と大きさを使う。
std::string ExecutableId();

// ファイルに入っているEXEの番号。動いているEXEのExecutableIdと同じになる。
std::string ExecutableIdOf(std::span<const std::byte> file);
