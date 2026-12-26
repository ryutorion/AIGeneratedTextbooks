#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "ReleaseQueue.h"
#include "SwapChain.h"

#include <windows.h>
#include <d3d12.h>

#include <array>
#include <cstddef>
#include <deque>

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

    // 次の枠を使い始める。空いていなければ、空くまで待つ。listCountは、このフレームで使うコマンドリストの数。
    void BeginFrame(std::size_t listCount);

    // index番目のコマンドリストに、record(list)の命令を記録する。番号が違えば、別々のスレッドから同時に呼べる。
    template <typename Function> void Record(std::size_t index, Function&& record)
    {
        List& list = slots_[index_].lists[index];
        record(list.commands.Begin());
        list.closed = list.commands.End();
    }

    // 最後に送ったフレームが終わると、付く印。
    const CommandQueue& Queue() const { return queue_; }
    UINT64 LastSubmitted() const { return lastSubmitted_; }

    // index番目のコマンドリストの前で、GPUに、otherの印の番号まで待たせる。1フレームに1回だけ使える。
    void WaitBefore(std::size_t index, const CommandQueue& other, UINT64 value) { wait_ = {&other, value, index}; }

    // コマンドリストを番号の順に送り、見せる。GPUの完了は待たず、次の枠へ進む。
    void EndFrame(SwapChain& swapChain);

private:
    // GPUが使い終わるまで、上書きも解放もできないもの。
    struct List
    {
        List(const Device& device, const wchar_t* name) : commands(device, D3D12_COMMAND_LIST_TYPE_DIRECT, name) {}

        CommandContext commands;
        ID3D12CommandList* closed = nullptr; // 記録を終えたもの
    };
    struct Slot
    {
        std::deque<List> lists;    // 足りなくなったら増やす。増やしても、前の要素は動かない
        std::size_t listCount = 0; // このフレームで使う数
        UINT64 finished = 0; // この番号の印が付けば、枠は空いている
    };

    const Device& device_;
    CommandQueue& queue_;
    std::array<Slot, Count> slots_;
    UINT index_ = 0;
    UINT64 lastSubmitted_ = 0;
    struct WaitPoint
    {
        const CommandQueue* queue = nullptr; // 待たないなら、nullptr
        UINT64 value = 0;
        std::size_t index = 0;
    };
    WaitPoint wait_;
    ReleaseQueue releases_;
};
