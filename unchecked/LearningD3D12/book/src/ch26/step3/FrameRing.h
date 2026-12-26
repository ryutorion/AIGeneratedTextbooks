#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "ReleaseQueue.h"
#include "SwapChain.h"

#include <windows.h>
#include <d3d12.h>

#include <array>
#include <optional>

// 同時に進めるフレームの置き場所。Count個の枠を、順番に使い回す。
// queueより後に作り、先に壊す。
class FrameRing
{
public:
    static constexpr UINT Count = 2; // 同時に進めるフレームの数

    FrameRing(const Device& device, CommandQueue& queue);
    ~FrameRing();

    FrameRing(const FrameRing&) = delete;
    FrameRing& operator=(const FrameRing&) = delete;

    // 次に使う枠の番号。バックバッファーの番号とは別のもの。
    UINT CurrentIndex() const { return index_; }

    // GPUが使っているかもしれない物を、預ける場所。
    ReleaseQueue& Releases() { return releases_; }

    // 次に使う枠を、GPUが使い終わるまで待つ。入力を読む直前に呼ぶと、遅延が小さくなる。
    void WaitForFreeSlot() const;

    // 次の枠で記録を始める。空いていなければ、空くまで待つ。
    ID3D12GraphicsCommandList10* BeginFrame();

    // 記録を終えて送り、見せる。GPUの完了は待たず、次の枠へ進む。
    void EndFrame(SwapChain& swapChain);

private:
    // GPUが使い終わるまで、上書きも解放もできないもの。
    struct Slot
    {
        std::optional<CommandContext> commands;
        UINT64 finished = 0; // この番号の印が付けば、枠は空いている
    };

    CommandQueue& queue_;
    std::array<Slot, Count> slots_;
    UINT index_ = 0;
    ReleaseQueue releases_;
};
