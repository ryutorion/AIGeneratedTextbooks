#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Device.h"
#include "GpuMemory.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

// 画像を、別のスレッドとコピーキューで読み込む。頼む側は待たない。
class TextureLoader
{
public:
    // threadCount枚までを、同時に読む。1つにつき、24MBのバッファーを使う。
    TextureLoader(const Device& device, GpuMemory& memory, std::size_t threadCount);
    // 読んでいる途中の物は終わらせる。まだ始めていない物は捨てる。
    ~TextureLoader();

    TextureLoader(const TextureLoader&) = delete;
    TextureLoader& operator=(const TextureLoader&) = delete;

    // 読み込みを頼む。idは、どの画像かを頼む側が見分けるための番号。
    void Request(std::size_t id, std::filesystem::path path);

    struct Result
    {
        std::size_t id = 0;
        GpuResource texture; // 転送も終わっていて、すぐに読める。使い方はCommon
    };
    // 前に呼んでから終わった分を受け取る。失敗した物があれば、その例外を投げる。
    std::vector<Result> TakeFinished();

private:
    struct Job
    {
        std::size_t id = 0;
        std::filesystem::path path;
    };

    // スレッドごとに1つ。すべての物を自分だけで持ち、ほかのスレッドと取り合わない。
    struct Worker
    {
        explicit Worker(const Device& device);

        CommandQueue queue;
        CommandContext commands;
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        std::byte* mapped = nullptr;
    };
    void Run(Worker& worker);
    GpuResource Load(Worker& worker, const std::filesystem::path& path) const;

    const Device& device_;
    GpuMemory& memory_;
    std::deque<Worker> workers_; // 増やしても、番地が変わらない

    std::mutex mutex_; // 以下のすべてを守る
    std::condition_variable requested_;
    std::deque<Job> jobs_;
    std::vector<Result> finished_;
    std::exception_ptr error_;
    bool stopping_ = false;

    std::vector<std::jthread> threads_; // 最後に宣言し、上の値より先に終わらせる
};
