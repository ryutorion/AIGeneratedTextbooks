#pragma once

#include "CommandQueue.h"

#include <windows.h>

#include <deque>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

// GPUがまだ使っているかもしれない物を預かり、使い終わってから壊す。
class ReleaseQueue
{
public:
    // 預ける。描く側は、もうこの物を使わないこと。どんな型でもよい。
    template <typename T> void Retire(T&& object)
    {
        static_assert(!std::is_lvalue_reference_v<T>, "std::moveで渡してください");
        waiting_.push_back(std::make_unique<Holder<T>>(std::move(object)));
    }

    // フレームを送った直後に呼ぶ。ここまでに預かった物は、finishedの印が付けば壊してよい。
    void OnSubmitted(UINT64 finished);

    // 印が付いた分を壊す。待たない。
    void Collect(const CommandQueue& queue);

private:
    struct Base
    {
        virtual ~Base() = default;
    };
    template <typename T> struct Holder final : Base
    {
        explicit Holder(T&& object) : object(std::move(object)) {}
        T object;
    };
    struct Batch
    {
        UINT64 finished = 0;
        std::vector<std::unique_ptr<Base>> objects;
    };

    std::vector<std::unique_ptr<Base>> waiting_; // まだ、どの印を待つか決まっていない
    std::deque<Batch> batches_;                  // 古い順
};
