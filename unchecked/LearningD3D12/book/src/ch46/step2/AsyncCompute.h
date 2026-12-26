#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "FrameRing.h"
#include "GpuTimer.h"

#include <windows.h>
#include <d3d12.h>

#include <deque>

// 描画のキューと並んで進む、計算のキュー。フレームの枠ごとに、コマンドリストを1つ持つ。
class AsyncCompute
{
public:
    explicit AsyncCompute(const Device& device);

    // この枠を使い始める。FrameRingで、枠が空いたのを確かめてから呼ぶ。
    void BeginFrame(UINT frameIndex);

    GpuTimer& Timer() { return timer_; }
    const GpuTimer& Timer() const { return timer_; }

    // record(list)の命令を記録して送る。GPUは、otherの印の番号まで待ってから始める。戻り値は、終わると付く印。
    template <typename Function> UINT64 Submit(const CommandQueue& other, UINT64 value, Function&& record)
    {
        CommandContext& commands = commands_[frame_];
        ID3D12GraphicsCommandList10* list = commands.Begin();
        record(list);
        timer_.EndFrame(list);
        ID3D12CommandList* closed = commands.End();
        queue_.WaitFor(other, value);
        return queue_.Execute(closed);
    }

    const CommandQueue& Queue() const { return queue_; }

private:
    CommandQueue queue_;
    std::deque<CommandContext> commands_;
    GpuTimer timer_;
    UINT frame_ = 0;
};
