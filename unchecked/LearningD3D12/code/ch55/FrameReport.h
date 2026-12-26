#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

// 1フレームの記録。単位はミリ秒。
struct FrameSample
{
    double interval = 0.0; // 前のフレームの始まりから、このフレームの始まりまで
    double cpu = 0.0;      // メインスレッドが働いた時間。待った時間を含まない
    double gpu = 0.0;      // GPUが、最初の命令を始めてから、最後の命令を終えるまで
};

// フレームの間隔を決めている物。
enum class FrameLimit
{
    Cpu,
    Gpu,
    Wait, // どちらにも余裕がある。画面の更新などを待っている
};

FrameLimit FindFrameLimit(const FrameSample& sample);

// GPUの結果は、数フレーム遅れて届く。それを、元のフレームの記録に合わせる。
class FrameRecorder
{
public:
    // これからframeCount枚を記録する。記録の途中なら、最初からやり直す。
    void Start(std::size_t frameCount);

    // 1フレームの終わりに呼ぶ。gpuは、delay枚前のフレームの時間。記録がそろったら、trueを1回だけ返す。
    bool Add(double interval, double cpu, double gpu, std::size_t delay);

    std::span<const FrameSample> Samples() const { return samples_; }

private:
    std::vector<FrameSample> samples_;
    std::size_t frameCount_ = 0; // 0なら、記録していない
    std::size_t frame_ = 0;
};

// 人が読むための、数行の要約。
std::vector<std::string> DescribeFrames(std::span<const FrameSample> samples);

// 表計算ソフトで開ける形で書く。
void SaveFrames(const std::filesystem::path& path, std::span<const FrameSample> samples);
