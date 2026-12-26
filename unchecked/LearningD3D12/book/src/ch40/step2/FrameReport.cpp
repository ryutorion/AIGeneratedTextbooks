#include "FrameReport.h"

#include "Statistics.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <ranges>
#include <stdexcept>

FrameLimit FindFrameLimit(const FrameSample& sample)
{
    constexpr double busy = 0.9; // 間隔の9割を超えて働いていれば、余裕がないとみなす
    const double longest = std::max(sample.cpu, sample.gpu);
    if (longest < sample.interval * busy)
    {
        return FrameLimit::Wait;
    }
    return sample.cpu >= sample.gpu ? FrameLimit::Cpu : FrameLimit::Gpu;
}

void FrameRecorder::Start(std::size_t frameCount)
{
    samples_.clear();
    frameCount_ = frameCount;
    frame_ = 0;
}

bool FrameRecorder::Add(double interval, double cpu, double gpu, std::size_t delay)
{
    if (frameCount_ == 0)
    {
        return false;
    }
    if (samples_.size() < frameCount_)
    {
        samples_.push_back({.interval = interval, .cpu = cpu});
    }
    if (frame_ >= delay) // 記録を始める前のフレームの結果は、捨てる
    {
        samples_[frame_ - delay].gpu = gpu;
    }
    ++frame_;
    if (frame_ < frameCount_ + delay)
    {
        return false;
    }
    frameCount_ = 0;
    return true;
}

std::vector<std::string> DescribeFrames(std::span<const FrameSample> samples)
{
    std::vector<std::string> lines;
    const auto describe = [&](const char* name, double FrameSample::*member)
    {
        const auto values = samples | std::views::transform(member) | std::ranges::to<std::vector>();
        const Summary summary = Summarize(values);
        lines.push_back(std::format("{} 中央値 {:6.2f}  99% {:6.2f}  最大 {:6.2f} ミリ秒", name, summary.median,
                                    Percentile(values, 99.0), summary.largest));
    };
    describe("間隔", &FrameSample::interval);
    describe("CPU ", &FrameSample::cpu);
    describe("GPU ", &FrameSample::gpu);

    std::array<std::size_t, 3> counts{};
    for (const FrameSample& sample : samples)
    {
        ++counts[static_cast<std::size_t>(FindFrameLimit(sample))];
    }
    lines.push_back(std::format("間隔を決めた物: CPU {}枚、GPU {}枚、待ち {}枚", counts[0], counts[1], counts[2]));
    return lines;
}

void SaveFrames(const std::filesystem::path& path, std::span<const FrameSample> samples)
{
    std::ofstream file(path);
    file << "frame,interval_ms,cpu_ms,gpu_ms\n";
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        file << std::format("{},{:.4f},{:.4f},{:.4f}\n", i, samples[i].interval, samples[i].cpu, samples[i].gpu);
    }
    file.close();
    if (!file)
    {
        throw std::runtime_error("フレームの記録を保存できません");
    }
}
